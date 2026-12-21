// Theme, menu, copy buttons, the marker in "On this page", and the search. Without it, the pages still read.
(() => {
  const all = (query, root = document) => [...root.querySelectorAll(query)];
  const one = (query, root = document) => root.querySelector(query);
  const searchFile = document.currentScript.dataset.search;

  // Theme: follows the system until the reader picks one
  const root = document.documentElement, theme = one(".theme"), dark = matchMedia("(prefers-color-scheme: dark)");
  const isDark = () => (root.dataset.theme ? root.dataset.theme === "dark" : dark.matches);
  const nameTheme = () => { theme.title = `Use the ${isDark() ? "light" : "dark"} theme`; theme.setAttribute("aria-label", theme.title); };
  theme.onclick = () => {
    root.dataset.theme = isDark() ? "light" : "dark";
    try { localStorage.setItem("vail-theme", root.dataset.theme); } catch { /* the choice lasts for this page */ }
    nameTheme();
  };
  dark.addEventListener("change", nameTheme);
  nameTheme();

  // Menu, which folds away on small screens
  const menu = one("#site-menu"), openMenu = one(".open-menu");
  const toCurrent = () => { const now = one("[aria-current]", menu); if (now) menu.scrollTop = now.offsetTop - menu.clientHeight / 2; };
  const menuOpen = () => document.body.classList.contains("menu-open");
  const showMenu = (on) => {
    document.body.classList.toggle("menu-open", on);
    openMenu.setAttribute("aria-expanded", on);
    openMenu.textContent = on ? "Close" : "Menu";
    if (on) toCurrent();
  };
  openMenu.onclick = () => showMenu(!menuOpen());
  matchMedia("(max-width: 900px)").addEventListener("change", () => showMenu(false));
  addEventListener("pageshow", (e) => { if (e.persisted) showMenu(false); });
  toCurrent();

  // Copy buttons. Some browsers refuse the clipboard to a page, but still copy what is selected.
  const copy = async (code) => {
    try { await navigator.clipboard.writeText(code.textContent); return true; } catch { /* try the selection */ }
    getSelection().selectAllChildren(code);
    const done = document.execCommand("copy");
    if (done) getSelection().removeAllRanges();
    return done;
  };
  for (const block of all(".code:not(.diagram)")) {
    const button = document.createElement("button");
    button.className = "copy";
    button.textContent = "Copy";
    button.onclick = async () => {
      button.textContent = await copy(one("pre code", block)) ? "Copied" : "Press Ctrl+C";  // the code stays selected
      setTimeout(() => { button.textContent = "Copy"; }, 1500);
    };
    block.append(button);
  }

  // "On this page": folds away after a choice, and marks the section on screen
  const short = one(".sections-short");
  short?.addEventListener("click", (e) => { if (e.target.closest("a")) short.open = false; });
  const side = one(".sections"), links = side ? all("a", side) : [], heads = links.map((a) => document.getElementById(decodeURIComponent(a.hash.slice(1))));
  if (links.length) {
    let waiting = false, last = -1;
    const follow = () => {
      waiting = false;
      let now = -1;
      heads.forEach((h, i) => { if (h && h.getBoundingClientRect().top < 130) now = i; });
      if (scrollY > 0 && innerHeight + scrollY >= root.scrollHeight - 2) now = links.length - 1;
      if (now === last) return;
      links.forEach((a, i) => a.classList.toggle("now", i === now));
      last = now;
      if (now >= 0 && side.clientHeight) side.scrollTop = links[now].offsetTop - side.clientHeight / 2;
    };
    addEventListener("scroll", () => { if (!waiting) { waiting = true; requestAnimationFrame(follow); } }, { passive: true });
    follow();
  }

  // Search
  const box = one("dialog.search"), input = one("input", box), count = one(".count", box), list = one(".results", box);
  let index = null, chosen = 0;
  const load = () => {
    if (index) return;
    index = [];
    const script = document.createElement("script");
    script.src = searchFile;
    script.onload = () => {
      index = window.searchIndex.map(([title, place, url, text]) => ({ title, place, url, text, t: title.toLowerCase(), x: text.toLowerCase(), p: place.toLowerCase() }));
      search();
    };
    script.onerror = () => { index = null; count.textContent = "The search didn't load. Reload the page to try again."; };
    document.head.append(script);
  };
  const letter = /[a-z0-9_]/;
  // 3: the whole word, 2: the start of a word, 1: somewhere inside, 0: not there
  const match = (text, word) => {
    let best = 0;
    for (let at = text.indexOf(word); at >= 0 && best < 3; at = text.indexOf(word, at + 1)) {
      const start = at === 0 || !letter.test(text[at - 1]) || !letter.test(word[0]);
      const end = at + word.length === text.length || !letter.test(text[at + word.length]);
      best = Math.max(best, start && end ? 3 : start ? 2 : 1);
    }
    return best;
  };
  const score = (entry, words, phrase) => {
    let sum = entry.t === phrase || entry.t.startsWith(`${phrase}(`) ? 200 : 0;
    if (words.length > 1) sum += entry.t.includes(phrase) ? 60 : entry.x.includes(phrase) ? 25 : 0;
    for (const word of words) {
      const title = match(entry.t, word), text = match(entry.x, word), place = match(entry.p, word);
      if (!title && !text && !place) return 0;
      sum += [0, 12, 45, 80][title] + [0, 1, 4, 10][text] + (entry.p.endsWith(`: ${word}`) ? 60 : place > 1 ? 4 : 0);  // the section of a row, such as Bus
    }
    return sum - Math.min(entry.t.length, 80) / 10;  // a short title fits better than a long one
  };
  const safe = (text) => text.replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const mark = (text, words) => {
    const pattern = new RegExp(words.map((w) => w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).sort((a, b) => b.length - a.length).join("|"), "gi");
    let out = "", at = 0;
    for (const m of text.matchAll(pattern)) { out += `${safe(text.slice(at, m.index))}<mark>${safe(m[0])}</mark>`; at = m.index + m[0].length; }
    return out + safe(text.slice(at));
  };
  const excerpt = (entry, words) => {
    const places = words.map((w) => entry.x.indexOf(w)).filter((at) => at >= 0);
    let from = Math.max(0, (places.length ? Math.min(...places) : 0) - 50);
    if (from) from = entry.text.indexOf(" ", from) + 1;
    return (from ? "... " : "") + entry.text.slice(from, from + 150) + (entry.text.length > from + 150 ? " ..." : "");
  };
  const choose = (n) => {
    const rows = all("a", list);
    if (!rows.length) return;
    chosen = (n + rows.length) % rows.length;
    rows.forEach((a, i) => a.classList.toggle("now", i === chosen));
    rows[chosen].scrollIntoView({ block: "nearest" });
  };
  const find = (phrase) => {
    const words = [...new Set(phrase.split(" ").filter(Boolean))];
    if (!words.length) return { words, found: [] };
    return { words, found: index.map((entry) => ({ entry, s: score(entry, words, phrase) })).filter((f) => f.s > 0).sort((a, b) => b.s - a.s) };
  };
  const search = () => {
    const phrase = input.value.trim().toLowerCase().replace(/\s+/g, " ");
    list.textContent = "";
    count.textContent = "";
    if (!phrase || !index?.length) return;
    let { words, found } = find(phrase);
    if (!found.length && /[.()]/.test(phrase)) ({ words, found } = find(phrase.replace(/[.()]+/g, " ").trim()));  // bus.base_kv is base_kv in the table of Bus
    count.textContent = found.length ? `${found.length} ${found.length === 1 ? "result" : "results"}${found.length > 25 ? ", the best 25 shown" : ""}` : "Nothing found. Try fewer or shorter words.";
    list.innerHTML = found.slice(0, 25).map(({ entry }) => `<li><a href="${safe(entry.url)}"><b>${mark(entry.title, words)}</b><small>${safe(entry.place)}</small><p>${mark(excerpt(entry, words), words)}</p></a></li>`).join("");
    list.scrollTop = 0;
    choose(0);
  };
  const openSearch = () => { showMenu(false); load(); if (!box.open) box.showModal(); input.select(); };
  one(".open-search").onclick = openSearch;
  one(".close", box).onclick = () => box.close();
  input.oninput = search;
  box.addEventListener("click", (e) => { if (e.target === box || (e.target.closest("a") && !e.ctrlKey && !e.metaKey)) box.close(); });
  box.addEventListener("keydown", (e) => {
    if (e.key === "ArrowDown" || e.key === "ArrowUp") { e.preventDefault(); choose(chosen + (e.key === "ArrowDown" ? 1 : -1)); }
    if (e.key === "Enter" && e.target === input) { e.preventDefault(); one("a.now", list)?.click(); }
  });
  addEventListener("keydown", (e) => {
    const typing = /^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement?.tagName);
    if ((e.key === "/" && !typing && !e.ctrlKey && !e.metaKey && !e.altKey) || (e.key.toLowerCase() === "k" && (e.ctrlKey || e.metaKey))) { e.preventDefault(); openSearch(); }
    if (e.key === "Escape" && menuOpen()) { showMenu(false); openMenu.focus(); }
  });
})();
