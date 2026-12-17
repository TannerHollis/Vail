# Versions of a model

**Status: all six steps are built: permanent identities, the comparison, safe saving, the review of changes, the history in the file, and
issued studies.**

Vail keeps the history of every model, lets people work on copies, and brings their changes together again. It does this behind the
commands that everybody knows: **Open**, **Save**, **Save As**, and **Export**. Nobody has to learn a new system.

## Who this is for

Power engineers keep models as files on OneDrive or on a company server, and few of them have used version control. So the rule for
every part of this plan is: **someone who knows nothing about it must be able to work as they do today, and lose nothing.**

| What you do | What you notice | What Vail does |
| --- | --- | --- |
| **Open** a model | It opens | Works on a copy on your computer. The file on the server stays free for others |
| **Save** | It is saved | Adds a version to the history, with a description that it writes itself |
| **Save As** | A new file | The new file remembers which version it came from, so its changes can go back later |
| **Export** | A file to send out | Writes one frozen version, without the history |
| **Save**, and someone else saved first | Vail asks: review their changes, or save as another file | Compares both with the version that you opened |

These words of version control never appear in the window: commit, branch, merge, conflict, repository, main. The window says
*version*, *copy*, *review changes*, and *bring in changes*.

## Rules

1. **Saving is never harder than today**, unless someone else changed the same file. Vail asks for no names or notes.
2. **Nobody's work is overwritten in silence.** If the file changed since you opened it, you review the changes or save another file.
3. **Vail never guesses.** If two people changed the same value, you choose.
4. **A version never changes.** To go back to one, you open it, and saving makes it the newest version. The history can be cleared as
   a whole, but not in silence: a permanent entry says who did it and when.
5. **You can always get out.** Cancel and **Save As** always work, also without a network, and your own copy is safe in the meantime.
6. **Vail compares equipment, not text.** A result that would be a broken model is refused, with the reason.
7. **A model is one file.** You can copy, rename, move, or mail it, and nothing that belongs to it stays behind.

## How it is used

### Two people, one file

1. Ana and Ben both open `North.vail` from the server.
2. Ben changes a rating and saves. The file now has his version.
3. Ana adds a line and saves. The file isn't the one that she opened, so Vail shows: *Ben saved this model at 10:32, after you opened it.*
4. Ana chooses **Review Changes**. The list shows his rating and her line. Nothing overlaps, so everything is already ticked.
5. She clicks **Save Both**. The file has the line and the rating.

If both had changed the same rating, the list would show both values, and Ana would have to choose one before she can save.

### A study that must not affect the model

1. Open `North.vail`, and choose **Save As** with the name `North - Line 5.vail`.
2. Work on it for as long as you like. `North.vail` doesn't change.
3. To finish, open `North.vail` and choose **File > Bring In Changes** with the name of the copy. Vail lists what is new in the copy.
4. Leave out what was only a trial, and save.

### What did we send them in May?

1. Choose **File > Version History**. The list has every saved version with its time, its author, and what changed.
2. Select the one from May. Vail marks on the diagram what is different today.
3. **Open** it to look at it, or **Export** it again.

### Do the settings from 2026 still hold?

1. Open the issued study. It shows the results as they were sent out.
2. Click **Check Against a Model**, and choose the model of today. The panel lists the results that are different.
3. Click **Search Again**, because another outage may be the worst one now.

## Step 1: Permanent identities (built)

Every record gets a hidden identity (`uid`) that never changes and is never used again. The numbers stay as they are: they are what
you see, and what records use to refer to each other.

- **What gets one:** equipment, substations, mutual couplings, relay groups, the devices and elements in them, studies, contingencies,
  saved cases, and custom pair cases. A pair has none: its two relays and its type say which one it is. The same holds for the cases that
  a search found, and for the coverage of a relay.
- **New items** get a random one. Pasted copies also get new ones. Renaming or renumbering keeps it.
- **Older files** have none. Vail derives them from the type and number of each item, so that the same old file always gets the same
  ones. Two old files that were changed separately may have the same number for different equipment. Comparing them can then match the
  wrong items, so the comparison says when it relies on numbers.
- **Fingerprints** of searches must come out the same as before for an unchanged network. They leave identities out, and keep the version
  number that they contain today (5), whatever the version of the file is.

**Done when:** identities survive saving, undo, copy and paste, scripts, and import; every old test file opens; and no saved search goes
out of date from opening an old file in the new version.

## Step 2: Compare (built)

Compare any two models: two files, or the open model and its saved version.

**The result** is a list of added, deleted, and changed items, with each changed value before and after, in the units of the dialogs.

- **The base MVA** may differ. Vail then converts one side first. Otherwise every impedance would seem changed.
- **Moves on the diagram** are listed apart, so that they don't hide changes that matter.
- **Accepted numbers and searches** are also apart, because they follow from the rest.

**In the window:** a panel with the list grouped by type, filters, and marks on the diagram for added, changed, and deleted equipment. A
click in the list shows the equipment. The list can be saved as a table.

**In Python:** `vail.compare(a, b)` gives the same list.

**Done when:** comparing a model with itself is empty, also after saving and opening it; and for random edits, applying the list to the
first model gives exactly the second one.

## Step 3: Safe saving (built)

This is the part that protects people, so it came first and works by itself. The guide describes it in *How saving protects your work*.

**Saving** compares the file with what it was when you opened it. If someone else saved it, Vail writes nothing, and offers the review of
step 4 or **Save As**. A hidden file beside the model makes others wait for the moment of the save.

**A version has a random name**, like the hash of a commit, in the first lines of the file. A hash of the contents wouldn't help on a slow
server, because computing it means reading the whole file. The name can be read with the first 4 KB. The hash is still there: it decides
when the name, the size, and the time don't agree.

**Copies of models** on your computer make large models on slow servers open quickly. Vail opens the copy if the file still shows the same
version, and compares the whole file in the background.

**Unsaved work** is written to your computer within five seconds, and is offered after a crash.

**While you work**, Vail looks at the file every 30 seconds, in the background. The status bar shows a newer version.

### OneDrive {#onedrive}

OneDrive copies files between computers with a delay. If two people save within that delay, both saves succeed, and OneDrive later keeps
one of them under another name, such as `North-ANA-PC.vail`. No program can prevent this, but Vail notices it. Each version stores the name
that its file had. If a file beside the model has another name than it was saved under, and a version that the model doesn't know, then the
status bar offers to bring in its changes. The same holds for people who were offline.

## Step 4: Review changes (built)

The review looks at three models: the one that both sides started from, yours, and theirs. The first one is what tells "you deleted this
line" from "someone else added it". After opening, it is the model as opened.

| You | The other side | Result |
| --- | --- | --- |
| Changed | Not changed | Yours |
| Not changed | Changed | Theirs |
| Same change | Same change | That change |
| Changed | Changed differently | You choose |
| Deleted | Changed | You choose |
| Deleted | Only moved on the diagram | Deleted |
| Deleted something | Added something that needs it, such as a relay group on the deleted line | Keep both, or delete both |

**In the window**, this is the **Review** panel, with a tick for each change and a column for each side. Choices that are open are
at the top, and everything else is already ticked. The diagram marks what the result changes in the open model.

**Values that belong together stay together.** If you change R1 of a line and someone else changes X1, each change is fine, but the
result is a line that nobody entered. So you choose between groups of fields: the impedances, the ratings, the connection, the position
on the diagram. For relays the unit is one element.

**Numbers.** If two different items have the same number, one of them gets a new one, and every reference to it follows. For buses,
the review says so, because bus numbers are used outside Vail. It isn't a question: one of the two has to change in any case, and theirs
is already in a file that others can have. Two new items with the same name are also mentioned, because they can be the same thing twice.

**Leaving changes out.** You can leave out anything that nothing else needs. If you leave out a line, its relays stay out too.

**Positions on the diagram** never need a choice. If both sides moved something, theirs stays, and the list says so.

**Clean-up isn't a choice.** If you delete a line, the cases that had it out of service lose that outage. If the line stays after all,
so does the outage.

**Undo** can't go back behind a review, because it would take out the changes of the other person.

**Before the result is saved**, it goes through the same checks as a file that is opened, and through the model check. Problems that were
there before don't stop you. New ones do. Searches for worst cases that no longer fit are marked, as they are today.

**Done when:** for random edits on two sides, the result doesn't depend on who reviews, apart from numbers and positions; nothing refers
to a missing item; a second review without new changes is empty; and each case in the table has a test.

## Step 5: History (built)

Every save adds a version. The history is **in the model file itself**.

**Why in the file?** People copy, rename, move, and mail files. A folder beside the file would be left behind the first time, and then
neither the history nor the common starting point of two copies could be found. In the file, **Save As** makes a working copy without any
further step: the new file has the same history up to that point, so Vail finds where the two parted. This also works years later, and
for a file that came back by mail.

What this costs, and how to limit it:

- **Size.** A version is stored as its differences from the next one. A whole model follows when the differences since the last one add up to
  an eighth of the model. The model of today is stored whole, so that opening stays fast.
- **Damage.** Each version has a fingerprint (SHA-256). If a part of the history is damaged, the model of today still opens.
- **Reading it elsewhere.** A `.vail` file is compressed with gzip, so other programs can unpack the text. A `.json` file has the text itself.
- **Things you didn't mean to send.** A file with its history also contains what you deleted. This is why **Export** exists, and why
  attaching a model to a mail is worth a hint in the guide.

Measured with small changes, 1,000 saves, and a model of 3,000 buses without relays:

| | Without history | With 1,000 versions |
| --- | --- | --- |
| Size of the file | 4.24 MB | 4.71 MB |
| Save | 28 ms | 207 ms |
| Open the model | | 31 ms |
| Restore the oldest version | | 1.24 s |

The 6-bus sample grows from 57 to 578 KB. These are sizes without compression.

**Descriptions write themselves.** The comparison gives them: *Line 5 added, 2 ratings changed*. You can add a name to a version
at any time afterwards, such as "As sent to the utility". Saves that change nothing add nothing. Nothing is ever thrown away by itself.

**Version History** is a panel with one row for each version: time, author, and description. A filter shows only named ones. From a row you
compare, open, or export it. A graph of copies isn't needed: a version that brought in changes says from which file.

**Bring In Changes** takes another file and finds the last version that both have in common. Then it is the review of step 4. Vail
remembers what you left out, and doesn't offer it again as if it were new. Two files without common history can only be compared. Here the
open model is the main one, so its numbers and names stay if both can't have theirs. The result can be undone until you save.

**Clear History** removes the earlier versions, for example before a model goes to another company, or if the file has become too large.

- Vail first says what is lost: how many versions, from when, that this can't be undone, and that copies made with **Save As** may no longer
  find a common version. Then their changes can be compared, but not brought in with a review. The safe choice is the default. Vail offers
  **Export** beside it, because that gives a file without history and keeps the original as it is.
- Nothing changes until you save. Until then, **Undo** brings the history back.
- The next save records it as an entry that stays: *History cleared by Ana on 12 March 2027: 214 versions since 3 May 2026*. Clearing the
  history again keeps these entries.
- If someone else saved the file in the meantime, their version is reviewed first, as with any save.
- The entry proves nothing to an auditor: anyone can edit a text file. Copies of the file from before still have their history.

**Export** writes one version without the history, marked as exported, with the version it came from. Opened in Vail, it says what it is.
Saving over it asks for another name, so the copy that you sent out stays as it was.

**Done when:** every version opens to exactly the model that was saved; a file cut off or changed at any place still opens its model of today
or says what is wrong; a cleared history leaves its entry and nothing of the old versions in the file; and copies that were renamed,
moved, and exchanged by mail find their common version.

## Step 6: Issued studies (built)

An issued study is an export with its results: the numbers, the settings of the study, the version of Vail, and the report.

- **Why store the results?** The same model gives the same answer only with the same version of Vail. A later version can have a corrected
  solver. Opening an issued study shows the stored results. If solving it again gives something else, Vail shows both and says which
  versions they come from.
- **Check Against a Model** solves the study on the model of today. There are two levels: solving the accepted worst cases again, and a new
  search, because another outage may be the worst one now. The result says which of the two was done.
- A correction is a new issue. The old one stays, because Vail refuses to write over an issued study.

**How it is built.** Both questions, "does this version of Vail still get the same?" and "does it hold in this model?", are one operation: take
the issued cases into a model and solve them there. For the first question, that model is the issued study itself. The cases find their
equipment by its identity, also after it got another number or name.

**Whose settings count?** The equipment and relay settings are those of the model of today, because that is what is in service. The cases, the
margins, and the search settings are those of the issued study.

**The report** isn't stored as a document. It is made from the stored results, so it always has the issued numbers.

**Before issuing**, Vail lists what isn't ready: pairs that were never searched, searches from before a change, cases without a solution, and
results that nobody accepted. None of them prevents it.

**What is left out:** single cases outside a study have no stored results. The version number of Vail tells versions apart only if it goes up
with each change of the solver.

**Done when:** an issued study opens with the same numbers after the model has changed; and a changed source impedance is reported with the
pairs that it affects.

## The file: .vail (built)

- **Compressed text.** The contents stay the JSON text of before. A binary format such as BSON was measured and gives nothing: it repeats every field
  name too. Compressed, a model with 3,000 buses goes from 4.3 to 0.43 MB.
- **gzip, and no format of our own.** Any other program can unpack a study, also in 20 years.
- **The newest version shows in the first 4 KB.** The stamp is in the comment of the gzip header, so the check on a server stays quick.
- **Two parts.** The study and what follows it (the history, or issued results) have a checksum each. Damage to the history can't touch the study.
- **Checked before it counts.** Vail unpacks each file that it made and compares it with the study, before it replaces the old file.
- **`.json` stays.** It is plain text, and **Save** never changes the type of a file that someone already uses.

## Where the code goes

| Part | Place | Notes |
| --- | --- | --- |
| Identities, comparison | `src/edit/records.cpp`, `src/project/compare.cpp` | Built |
| Review of three models | `src/project/merge.cpp` | Built. No Qt, so that scripts and tests can use it |
| History in the file | `src/project/history.cpp`, `src/project/delta.cpp` | Built. Version 7 of the file |
| Check before saving, copies on your computer | `src/project/model_file.cpp`, `src/app/local_copies.cpp` | Built |
| Compression, double-click | `src/io/gzip.cpp`, `src/app/file_type.cpp` | Built |
| Issued studies | `src/project/issued.cpp`, `src/app/issued_panel.cpp` | Built |
| Review, history | `src/app/review_panel.cpp`, `src/app/history_panel.cpp` | Built |
| Scripts | `python/vail` | `study.save()` follows the same rule: it refuses to overwrite a file that changed, and says so |

Each step works by itself, and comes with its tests and its part of the guide.

## Risks

- **A wrong review is worse than none.** It could put wrong settings in a model without anyone noticing. This is why Vail asks rather than
  guesses, why the checks come first, and why step 4 has the most tests.
- **People click through questions.** The question must therefore be rare, short, and name the person and the changes. The safe
  choice is the default.
- **Versions of Vail.** An older Vail would write the file without its history. The raised file version prevents it from opening the file.
- **Names are a record, not proof.** The author is the user name on the computer.

## Not planned

- Two people editing the same model at the same moment, live.
- A server of our own. Files on OneDrive and company servers are enough.
- An approval step before a model may change. Use the permissions of the folder for that: if you can't write to the file, then
  **Save As** still works, and someone with permission brings in your changes.

## Open questions

1. **Do approvals need to hold up in an audit**, for example for protection settings under NERC standards? Then names have to be proven, and
   that requires a server or signatures.
