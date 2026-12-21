# The Vail guide

This folder holds the guide to how Vail works. Read it as Markdown, starting with
[About this guide](01-about-this-guide.md), or download `Vail-Guide.pdf`, which has the same content with bookmarks and page
numbers. The same files also make a website with a search.

## Build the PDF and the website

After you change a chapter, run the following command from the top of the repository:

```shell
python docs/guide/build.py
```

The script writes `Vail-Guide.html` and `Vail-Guide.pdf` next to itself, and the website to `build/site`. It uses Microsoft Edge or
Google Chrome to make the PDF, and the `pypdfium2` package to find page numbers. The following table lists the files in this folder.

| Path | What it holds |
| --- | --- |
| `order.txt` | Parts and chapters, in reading order |
| `NN-name.md` | One chapter per file |
| `figures/` | Diagrams, as SVG |
| `images/` | Screenshots, in the light theme |
| `examples/` | Scripts that the worked examples run |
| `style.css`, `cover.html` | Look of the PDF |
| `web/` | The website: `make.py` writes the pages, `site.css` has the look, and `site.js` has the search and the menus |

To build only the website, which needs nothing but Python 3.12 or later, run the following command. Then open
`build/site/index.html`:

```shell
python docs/guide/build.py --web
```

The generated pages aren't in the repository. After each merge into `main` that changes the guide, the workflow
`.github/workflows/guide.yml` builds the website and publishes it on GitHub Pages. The website offers the PDF from the repository,
so rebuild the PDF and commit it with the chapters.

The following rules hold for the website:

- The address of a page is the name of its file without the number, so `09-short-circuit.md` becomes `short-circuit.html`. You can
  renumber a chapter, but if you rename it, links from other places stop working.
- The search finds every heading, every table row in the appendixes, and each table row in a chapter that starts with code.
- In the dark theme, `site.css` replaces each color of `figures/kit.py`. If you add a color there, add it to `site.css` too.
  A filter turns screenshots dark. If a screenshot is dark already, add it to `DARK` in `make.py`.
- The build fails if a link goes nowhere, or if a page has the same id twice.

## Style

Follow the [Google developer documentation style guide](https://developers.google.com/style). In short:

- Address the reader as *you*. Use the present tense and active voice.
- Write short sentences with one idea each. Use common words.
- Use sentence case for headings. Start task headings with a verb, and concept headings with a noun.
- Put conditions before instructions: "To undo the change, press **Ctrl+Z**."
- Introduce each list, table, figure, formula, and code block with a full sentence.
- Use numbered lists for steps, and bulleted lists for everything else. Use serial commas.
- Spell out an abbreviation where each chapter first uses it.
- Put user interface text in **bold**, and code, file names, and field names in `code font`.
- Write link text that says where the link goes. Don't write "click here" or "see above".
- Don't write "please", "simply", "just", "easy", "obviously", or "note that". Don't use "e.g." or "i.e.".
- Say what the software does now. Don't promise features.
- Give every figure alternative text.

## Markdown that the script understands

- The first line is `# Title`. Use `##` and `###` for sections, and `####` for headings without a number.
- The anchor of a heading is its text in lowercase with hyphens. To choose one, end the heading with `{#name}`.
- Link to another chapter like this: `[the fault solver](09-short-circuit.md#fault-types)`.
- Put formulas between `$` signs, or between `$$` signs on lines of their own. To number one, end it with `\tag{3}`, and refer
  to it as equation (9.3). The script supports `\frac`, `\sqrt`, `\left`, `\right`, `\begin{bmatrix}`, `\begin{cases}`,
  `\begin{aligned}`, `\text`, `\mathbf`, `\hat`, `\bar`, Greek letters, `\angle`, `\degree`, `\cdot`, and common operators.
- Start a code block with a language and, after it, an optional title. The languages are `cpp`, `python`, `json`,
  `shell`, `powershell`, `cmake`, `text` for diagrams in text, and `output` for what a program prints. Lines have up to 104 characters.
- A heading that starts with `### Worked example` puts everything up to the next heading of that level in a box.
- To make a notice, start a quote with one of `> **Note:**`, `> **Tip:**`, `> **Important:**`, `> **Caution:**`,
  `> **Try it:**`, `> **Key idea:**`, `> **Limitation:**`, and `> **In this chapter:**`.
- Put a figure on a line of its own: `![Alternative text](figures/name.svg "Caption")`. After it, `{small}` or `{medium}` makes it
  narrower.
- To check one chapter, run `python docs/guide/build.py --check 09`.
