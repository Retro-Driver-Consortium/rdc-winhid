# 0052. The window of the three Setups

Status: Proposed. Changes record 0011, section 3 (what the window shows) and
record 0033, section 3.1. The texts are drafts.

## 1. What changes

The wizard of dialog controls (`src/win32/setupwiz/setupwiz.c`) is replaced by
a window in the look of the settings window (record 0049): the steps on the
left, the page on the right, 592 by 380 pixels inside, sixteen colours, the
same on every Windows. It draws its own controls with `src/win32/ui/uikit.c`;
only the text fields and the open lists are Windows' own.

New pages: the first page of a second run (update, add or remove, repair,
remove everything), the folder (record 0050), what is to be done, progress as a
list of steps, a result that says what is installed, what is not and what to do,
and a page of its own for each reason why Setup cannot go on.

## 2. Engine and window

An engine gives codes and names, never sentences: `wizdata.h` has the
structures, `wizwin.h` the calls. One call shows one page and blocks until it is
answered; the calls for progress return at once. The window has a thread of its
own, as before. Three calls run on the window's thread while the engine waits and
write nothing: a row was ticked, a port was chosen, is this folder good.

`wiztext.c` has the sentence for each code, `wizpage.c` puts a page together
and draws it, `wizwin.c` is the window with its keyboard and boxes,
`wizbrowse.c` reads the folders for Browse, `wizart.c` draws.

## 3. Rules

- Nothing is ticked by Setup. "Select all found" leaves out what Windows serves.
- "Next" is grey while nothing is ticked, while the serial port cannot be used
  and, on a second run whose installed rows are fixed, while nothing is new.
- IDs, INF names and the whole plan stand under Details only.
- Cancel asks once the user has chosen something. From Install on, the window
  cannot be closed.
- On the last page Enter does what the button says; Esc never restarts Windows.
- A question that needs the user's word is a tick beside the plan, and Install
  waits for it. Going back takes the tick away.
- Each control is reached by Tab and has an Alt letter used once on the page.

## 4. Tests

- `demo/t_wizpage.c` builds and draws every state in two looks and three font
  sizes and refuses cut or overlapping text and double letters.
- `demo/t_wizwin.c` drives the window by its keys on a hidden desktop and
  checks what the engine is told.
- `demo/wizdemo.c` is the window with a pretend engine, for looking at it in a
  guest. It is not part of a release.
- Guests, with the engines: the rows of record 0011 for each family.
