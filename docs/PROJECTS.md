# Projects, branches, and snapshots

**Status: plan. Nothing on this page is built yet.**

A project keeps one approved model, and lets people work on copies of it without affecting each other. Each copy can be compared with the
approved model and merged into it. Studies stay tied to the exact model that they were made with.

## Words

| Word | Meaning |
| --- | --- |
| **Project** | Everything together: the model, its branches and snapshots, and the studies |
| **Model** | The network and its relay settings |
| **Main** | The branch with the approved model. It changes only through merges |
| **Branch** | A working copy, for one piece of work |
| **Snapshot** | A frozen version of a branch, with a name, note, author, and time. It never changes |
| **Study** | A coordination or power flow study. It belongs to a branch |
| **Issued study** | A study frozen together with its snapshot and results |

Two words need care, because Vail already uses them for something else:

- **Study** is now also the name of the whole file, as in **File > Open Study**. With projects, the file becomes a *model file*.
- **Branch** is also the power engineering word for a line or transformer. In the window, "branch" will only mean a working copy, and
  the few labels that use the other meaning will say "line or transformer". The guide will say "network branch" for that.

## Rules

1. **Nothing changes main without a merge.** The first edit on main offers to start a branch.
2. **A branch doesn't change by itself.** Changes to main arrive only when you choose **Update from Main**.
3. **A snapshot never changes.** To go back to one, you start a branch from it, or make it the next version of your branch.
4. **A study follows its branch until it is issued.** After that it is frozen.
5. **A merge never guesses.** If both sides changed the same thing, you choose. Every merge can be undone.
6. **Vail compares equipment, not text.** A merge that would leave a broken model is refused, with the reason.
7. **Projects are optional.** A single model file still opens, saves, and works as it does today.

## How it is used

### Planning a new line

1. Start the branch "Line 5" from main.
2. Add the line, and run power flow studies on it. Take snapshots on the way.
3. Choose **Merge into Main**. Vail lists the new line, two changed ratings, and six trial contingencies.
4. Leave the trial contingencies out. The line and the ratings go to main.

### Coordinating relays

1. Start the branch "Line 5 coordination" from main. The fault levels now hold still.
2. Set the relays and accept the worst cases.
3. Main has changed in the meantime. Choose **Update from Main**. Vail shows which pairs no longer have enough margin.
4. Fix them, and issue the study. The report names the snapshot.
5. Merge the relay settings and the decisions about the pairs.

### A year later

1. Open the issued study. It shows the model, settings, and results as they were.
2. Choose **Check Against Main**. Vail solves the study on the model of today, and lists the fault levels and margins that changed.

## What is there today, and what is missing

| Today | What it means for this plan |
| --- | --- |
| Every item is a record with its fields listed in one place (`src/io/study_fields.hpp`) | Comparing can walk the same list, so a new field is never forgotten |
| Undo keeps whole copies of the study | Snapshots fit in well |
| A new item gets the highest number plus one | Two branches give the same number to different equipment. A number is also used again after its item is deleted |
| Items refer to each other by number | If a merge changes a number, every reference has to follow |
| `edit::paste` gives copies new numbers, and `edit::renumber_bus` changes one everywhere | There is code to build on |
| A search for worst cases stores a fingerprint of the whole network and the relays | After a merge, Vail already knows that a search is out of date. But any change of the network marks every search |
| That fingerprint includes the version of the file format | Raising the version would mark every saved search as out of date, although nothing changed. Step 1 has to prevent that |
| Pairs and their cases belong to the model, not to a study | They merge with the relays, and not with the study that shows them |

## Step 1: Permanent identities

Every record gets a hidden identity (`uid`) that never changes and is never used again. The numbers stay as they are: they are what
you see, and what records use to refer to each other.

- **What gets one:** equipment, substations, mutual couplings, relay groups, the devices and elements in them, studies, contingencies,
  saved cases, pairs, and custom pair cases.
- **New items** get a random one. Pasted copies also get new ones. Renaming or renumbering keeps it.
- **Older files** have none. Vail derives them from the type and number of each item, so that the same old file always gets the same
  ones. Two old files that were changed separately may have the same number for different equipment. Comparing them can then match the
  wrong items, so the comparison says when it relies on numbers.
- **Fingerprints** of searches must come out the same as before for an unchanged network. They leave identities out, and keep the version
  number that they contain today (5), whatever the version of the file is.

**Done when:** identities survive saving, undo, copy and paste, scripts, and import; every old test file opens; and no saved search goes
out of date from opening an old file in the new version.

## Step 2: Compare

Compare any two models, also without a project: two files, or the open model and its saved version.

**The result** is a list of added, deleted, and changed items, with each changed value before and after, in the units of the dialogs.

- **The base MVA** may differ. Vail then converts one side first. Otherwise every impedance would seem changed.
- **Moves on the diagram** are listed apart, so that they don't hide changes that matter.
- **Accepted numbers and searches** are also apart, because they follow from the rest.

**In the window:** a panel with the list grouped by type, filters, and marks on the diagram for added, changed, and deleted equipment. A
click in the list shows the equipment. The list can be saved as a table.

**In Python:** `vail.compare(a, b)` gives the same list.

**Done when:** comparing a model with itself is empty, also after saving and opening it; and for random edits, applying the list to the
first model gives exactly the second one.

## Step 3: Projects, snapshots, and branches

### Storage

A project is a folder:

```
Western System/
  project.vail            name, format version, settings
  branches/               one small file per branch: its name, purpose, owner, and latest snapshot
  snapshots/              one file per snapshot: its parents, name, note, author, time, and version of Vail
  models/                 the models of the snapshots, as ordinary model files
  results/                the results of issued studies
  work/                   the unfinished work on each branch
```

- **Files for snapshots and models are written once.** Only the small branch files change. A save that fails, or a sync that stops
  halfway, therefore can't damage the history.
- **Models are ordinary model files.** You can open one without the project, or in 20 years.
- **The name of a model file is a fingerprint of its contents.** Equal models are stored once, and Vail can tell if a file was damaged. This
  needs a strong hash such as SHA-256. The short one that searches use isn't enough.
- **Size:** each snapshot stores the whole model. Measure this with a large model before making it any smarter.

**Why not one file?** Every save would have to write the whole history again, and two people could not work at once. A project can be
exported to a single file to send it to someone.

**Why not Git underneath?** It would bring history and sharing, but it merges lines of text, and it would have to be installed and
understood. The folder can still be kept in Git by those who want that.

### Saving

- **Save** (Ctrl+S) keeps your work on the branch, as today. It makes no snapshot.
- **Take Snapshot** asks for a name and a note.
- Vail takes one by itself before each merge and each update, so that you can go back.
- Changing to another branch saves the work on this one first. The undo history starts over.

### In the window

- The name of the branch is in the title bar, next to the name of the project. Main is marked as approved and not editable.
- A **History** panel shows the snapshots and branches as a graph. From it you open, compare, or name a snapshot, or start a branch.
- **File > New Project from Model** turns a model file into the first snapshot of main.

**Done when:** a project survives a program that is stopped in the middle of every write, in a test that tries each of them; and every
snapshot opens to exactly the model that was saved.

## Step 4: Merge

A merge looks at three models: yours, the other one, and the **last one that both had in common**. The third one is what tells "you
deleted this line" from "someone else added it".

| You | The other side | Result |
| --- | --- | --- |
| Changed | Not changed | Yours |
| Not changed | Changed | Theirs |
| Same change | Same change | That change |
| Changed | Changed differently | **Conflict**: you choose |
| Deleted | Changed | **Conflict**: you choose |
| Deleted something | Added something that needs it, such as a relay group on the deleted line | **Conflict**: keep both, or delete both |

**Values that belong together merge together.** If you change R1 of a line and someone else changes X1, each change is fine, but the
result is a line that nobody entered. So the unit of a merge is a group of fields: the impedances, the ratings, the connection, the
position on the diagram. For relays it is one element.

**Numbers.** If two different items have the same number, one of them gets a new one, and every reference to it follows. For buses,
Vail asks, because bus numbers are used outside Vail.

**Leaving changes out.** You can leave out anything that nothing else needs. If you leave out a line, its relays stay out too. Vail
remembers what was left out: a later merge offers it again, and Update from Main doesn't delete it from your branch. Without that, the
branch would seem to have a line that main had removed.

**Positions on the diagram** never cause a conflict. If both sides moved something, main's position stays, and the list says so.

**Pairs.** If two branches each made decisions about the same two relays, those are compared as one pair, although each branch made its
own record.

**Before a merge is accepted**, the result goes through the same checks as a file that is opened, and through the model checks for power
flow and fault data. Problems that main already had don't stop a merge. New ones do.

**Afterwards**, the searches for worst cases that no longer fit are marked, and the accepted numbers show what changed, as they do now.

**Update from Main** is the same operation in the other direction.

**Done when:** for random edits on two sides, the result doesn't depend on which side is merged into which, apart from numbers and
positions; nothing refers to a missing item; a second merge without new changes does nothing; and the cases above each have a test,
including a partial merge followed by an update.

## Step 5: Issued studies

**Issue Study** takes a snapshot and stores the results with it: the numbers, the settings of the study, the version of Vail, and
the report.

- **Why store the results?** The same model gives the same answer only with the same version of Vail. A later version can have a corrected
  solver. Opening an issued study shows the stored results. If solving it again gives something else, Vail shows both and says which
  versions they come from.
- **Check Against Main** solves the study on today's main. There are two levels: solving the accepted worst cases again, and a new search,
  because another outage may be the worst one now. The result says which of the two was done.
- A list of issued studies shows which ones were made with a model that has changed since, and whether the last check found a problem.
- A correction is a new issue. The old one stays, and points to the new one.

**Done when:** an issued study opens with the same numbers after main has changed and the branch is deleted; and a changed source impedance
in main is reported with the pairs that it affects.

## Step 6: Working together

This step depends on how a team shares the project. See the open questions.

- **Names:** snapshots and merges record who made them. In a shared folder this is the name of the Windows user. It is a record, not
  proof.
- **One person at a time on a branch.** Opening a branch that someone has open shows who, and opens it to read only.
- **Review:** a branch can be offered for a merge. Someone else sees the comparison, leaves notes, and accepts or returns it.
- **Who may merge into main** is a setting of the project. In a shared folder, anyone who can write to the files can get around it.
  Enforcing it takes a server.

**Done when:** two programs that work on one shared project at the same time never lose a snapshot or a merge, in a test that runs them
against each other.

## Where the code goes

| Part | Place | Notes |
| --- | --- | --- |
| Identities | `include/vail/core`, `src/io` | Raises the file version to 6 |
| Compare and merge | `include/vail/project`, `src/project` | No Qt, so that scripts and tests can use it |
| Storage | `src/project` | No Qt. All writes through one function that swaps finished files into place |
| Branch that is open | `src/app/document.*` | Already the only way to change a study |
| History, comparison, merge | New panels and dialogs in `src/app` | |
| Scripts | `python/vail` | Read history, compare, take snapshots, start branches. Merging into main from a script asks first in the window |

Each step works by itself, and comes with its tests and its part of the guide.

## Risks

- **A wrong merge is worse than no merge.** It could put wrong settings in an approved model without anyone noticing. This is why merges ask
  rather than guess, why the checks come first, and why step 4 has the most tests.
- **Too much ceremony for one person.** Someone who works alone shouldn't have to merge to fix a typo. Rule 7 covers this, and the first
  open question.
- **Shared folders with sync**, such as OneDrive, can deliver files late or make "conflicted copies" of them. Files that never change are safe.
  The branch files are the weak point, and need a test with such copies.

## Not planned

- Two people editing the same branch at the same moment.
- Branches of branches in the window. The history can hold them, so they can come later.
- Merging models that came from different files and share no history. Compare them instead.

## Open questions

1. **May main be edited directly in a project that only one person uses?** Suggested: yes, as a setting that is off at first.
2. **How will teams share a project?** A shared folder works with steps 1 to 5 as they are. A server adds real permissions, and is a
   much larger piece of work. Suggested: a shared folder first.
3. **Do approvals need to hold up in an audit**, for example for protection settings under NERC standards? Then names have to be proven, and
   that requires a server or signatures.
