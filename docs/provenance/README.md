# Provenance data

`source-files.tsv` lists, for every file that arrived from another repository or project, its path here, its path there, its earlier names, its SHA-256 at arrival and its class (moved, fork (whole at arrival; reduction pending), fork (kept identical; checked at build), or a copied record). `path-map.txt` has the old-to-new paths of the move from rdc-platform-drivers (platform commit 4dbd3ec), and `commit-map.txt` the old and new commit hashes of the history rewrite (imported commit messages are verbatim). Later arrivals add their rows.

Files that arrived from rdc-platform-drivers keep their dates and are exempt from the no-dates check by their rows in `source-files.tsv`. New files carry no dates.

The hash convention is one for every row: the SHA-256 of the file as git stores it, that is with LF line endings (the working tree shows CRLF through `.gitattributes`). For the TOUCHWIN arrival, whose upstream files have CRLF line endings, the SHA-256 of the upstream bytes is also kept, in the format of `sha256sum`, in `touchwin-upstream.sha256`, so that either can be checked against the reference tree.

The `platform_path` column holds the path in the source project: a path in rdc-platform-drivers for moved files, and a `touchwin:` path (relative to the root of the TOUCHWIN 1.0 tree; it starts with `src/`) for the files that arrived from TOUCHWIN 1.0. The `new_path` of those rows is their path at arrival; slice T1b of record 0002 moves them, and `path-map.txt` then records the old and new paths.

Every arrived file with a row here is exempt from the no-dates check: arrived files keep their notices, which carry a year.
