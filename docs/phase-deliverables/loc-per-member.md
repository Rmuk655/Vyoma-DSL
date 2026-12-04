# Lines of Code per Member

Method: `git blame -w -M -C` on every tracked file at `0947745` (branch `feature/vyoma-mlir-codegen`, 2026-11-14); only committed lines count, so local edits are not included. Each line that exists now counts for the author who wrote it; deleted lines do not count, and moved or copied lines count for their original author. Expected-output files (`*.expected`, `.mlir`, `.ll`, `.txt`, `.json`) and generated files are not counted. Squashed commits count for the author of the squash. Recount on the final `main` commit before submitting.

Command (prints member, code, tests, total):

```sh
git ls-tree -r --name-only HEAD -- src runtime CMakeLists.txt Makefile \
 | grep -vE '\.(expected|out|json|tokens|txt|mlir|ll)$' \
 | while read f; do git blame -w -M -C --line-porcelain HEAD -- "$f" | grep '^author-mail '; done \
 | sort | uniq -c | sort -rn
```

Run it again with `tests bench .github scripts Makefile.tests` for the second column. Nikunj's two emails are merged.

| Member | Compiler code (src, runtime, build files) | Tests, bench, CI, scripts | Total |
|---|---|---|---|
| Maka Nehith | 5663 | 427 | 6090 |
| Krishnan R | 1776 | 1842 | 3618 |
| Mahidhar | 3078 | 326 | 3404 |
| Jeshwanth Krishna | 2142 | 843 | 2985 |
| Nikunj Pokharel | 1446 | 1008 | 2454 |
| Praneeth Kodavati | 1210 | 0 | 1210 |
| Budde Dhathvi Charan | 523 | 230 | 753 |
| Total | 15838 | 4676 | 20514 |

Docs (`docs/`, README) are not counted; the course asks for lines of code.
