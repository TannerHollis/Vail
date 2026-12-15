#pragma once

#include <vale/core/network.hpp>

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vale::layout {

/// Deterministic Topological & Substation CAD Auto-Layout Engine for Arbitrary Power Networks.
/// Assigns grid-snapped (pos_x, pos_y) schematic coordinates to all buses using:
/// 1. BFS topological rank assignment from Slack/Generation sources to distribution loads
/// 2. Multi-pass Barycenter crossing minimization within each topological layer
/// 3. Minimum separation & 20-px CAD grid snapping so busbars and branch labels never collide
class SchematicAutoLayout {
public:
    static constexpr double kGridStep = 20.0;
    static constexpr double kColSpacing = 320.0;
    static constexpr double kRowSpacing = 230.0;
    static constexpr double kStartX = 160.0;
    static constexpr double kCenterY = 360.0;

    static double snap_to_grid(double v, double step = kGridStep) noexcept {
        return std::round(v / step) * step;
    }

    static void compute_layout(NetworkModel& net, bool force_recompute = false) {
        auto& buses = net.buses_mut();
        if (buses.empty()) return;

        if (!force_recompute) {
            bool all_positioned = true;
            for (const auto& b : buses) {
                if (!b.has_position) {
                    all_positioned = false;
                    break;
                }
            }
            if (all_positioned) return;
        }

        std::unordered_map<int, std::vector<int>> adj;
        for (const auto& b : buses) {
            adj[b.id] = {};
        }
        for (const auto& l : net.lines()) {
            adj[l.bus_from].push_back(l.bus_to);
            adj[l.bus_to].push_back(l.bus_from);
        }
        for (const auto& x : net.transformers_2w()) {
            adj[x.bus_primary].push_back(x.bus_secondary);
            adj[x.bus_secondary].push_back(x.bus_primary);
        }
        for (const auto& x3 : net.transformers_3w()) {
            adj[x3.bus_primary].push_back(x3.bus_secondary);
            adj[x3.bus_secondary].push_back(x3.bus_primary);
            adj[x3.bus_primary].push_back(x3.bus_tertiary);
            adj[x3.bus_tertiary].push_back(x3.bus_primary);
        }

        // 1. Assign topological layer (column) via BFS from Slack (or first PV/first bus)
        std::unordered_map<int, int> bus_layer;
        std::queue<int> q;

        for (const auto& b : buses) {
            if (b.type == BusType::Slack) {
                bus_layer[b.id] = 0;
                q.push(b.id);
            }
        }
        if (q.empty()) {
            bus_layer[buses.front().id] = 0;
            q.push(buses.front().id);
        }

        while (!q.empty()) {
            const int u = q.front();
            q.pop();
            const int lu = bus_layer[u];
            for (int v : adj[u]) {
                if (bus_layer.find(v) == bus_layer.end()) {
                    bus_layer[v] = lu + 1;
                    q.push(v);
                }
            }
        }

        // Handle any disconnected island buses
        int max_layer = 0;
        for (const auto& kv : bus_layer) {
            max_layer = std::max(max_layer, kv.second);
        }
        for (const auto& b : buses) {
            if (bus_layer.find(b.id) == bus_layer.end()) {
                bus_layer[b.id] = ++max_layer;
            }
        }

        // Group buses by layer
        std::vector<std::vector<int>> layers(static_cast<std::size_t>(max_layer + 1));
        for (const auto& b : buses) {
            layers[static_cast<std::size_t>(bus_layer[b.id])].push_back(b.id);
        }

        // Limit maximum buses per column to 4 by wrapping huge layers into subsequent columns
        std::vector<std::vector<int>> compact_layers;
        for (const auto& lyr : layers) {
            if (lyr.empty()) continue;
            for (std::size_t i = 0; i < lyr.size(); i += 4) {
                std::vector<int> chunk;
                for (std::size_t j = i; j < std::min(lyr.size(), i + 4); ++j) {
                    chunk.push_back(lyr[j]);
                }
                compact_layers.push_back(std::move(chunk));
            }
        }

        // 2. Initial vertical coordinate assignment
        std::unordered_map<int, double> y_pos;
        std::unordered_map<int, double> x_pos;

        for (std::size_t col = 0; col < compact_layers.size(); ++col) {
            const auto& col_buses = compact_layers[col];
            const double cx = snap_to_grid(kStartX + static_cast<double>(col) * kColSpacing);
            const double half = 0.5 * static_cast<double>(col_buses.size() - 1);
            for (std::size_t row = 0; row < col_buses.size(); ++row) {
                const int bid = col_buses[row];
                x_pos[bid] = cx;
                y_pos[bid] = snap_to_grid(kCenterY + (static_cast<double>(row) - half) * kRowSpacing);
            }
        }

        // 3. Multi-pass Barycenter crossing minimization across columns
        for (int iter = 0; iter < 6; ++iter) {
            for (std::size_t col = 1; col < compact_layers.size(); ++col) {
                auto& col_buses = compact_layers[col];
                std::unordered_map<int, double> bary;
                for (int bid : col_buses) {
                    double sum_y = 0.0;
                    int cnt = 0;
                    for (int nb : adj[bid]) {
                        sum_y += y_pos[nb];
                        ++cnt;
                    }
                    bary[bid] = (cnt > 0) ? (sum_y / cnt) : y_pos[bid];
                }
                std::sort(col_buses.begin(), col_buses.end(), [&](int a, int b) {
                    if (std::abs(bary[a] - bary[b]) > 1.0) return bary[a] < bary[b];
                    return a < b;
                });

                const double half = 0.5 * static_cast<double>(col_buses.size() - 1);
                for (std::size_t row = 0; row < col_buses.size(); ++row) {
                    const int bid = col_buses[row];
                    if (col_buses.size() == 1 && !adj[bid].empty()) {
                        // Align single-bus column with average Y of upstream neighbors
                        double upstream_y = 0.0;
                        int up_cnt = 0;
                        for (int nb : adj[bid]) {
                            if (x_pos[nb] < x_pos[bid]) {
                                upstream_y += y_pos[nb];
                                ++up_cnt;
                            }
                        }
                        if (up_cnt > 0) {
                            y_pos[bid] = snap_to_grid(upstream_y / up_cnt);
                        } else {
                            y_pos[bid] = snap_to_grid(kCenterY);
                        }
                    } else {
                        y_pos[bid] = snap_to_grid(kCenterY + (static_cast<double>(row) - half) * kRowSpacing);
                    }
                }
            }
        }

        // 4. Write coordinates back to NetworkModel buses
        for (auto& b : buses) {
            if (force_recompute || !b.has_position) {
                b.pos_x = x_pos[b.id];
                b.pos_y = y_pos[b.id];
                b.has_position = true;
            }
        }
    }
};

} // namespace vale::layout
