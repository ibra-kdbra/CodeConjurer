# Source of the wiki

These files are the pages of the [CodeConjurer wiki](https://github.com/ibra-kdbra/CodeConjurer/wiki). Edit them here, so that changes are reviewed together with the code.

| File | Page |
|---|---|
| `Home.md` | start page |
| `Project-Overview.md` | every project with an example; generated from the main `README.md` |
| `Project-Categories.md` | projects by topic; the tables are generated from `scripts/projects.json` |
| `Getting-Started.md` | build, test and run |
| `Contributing.md` | how to contribute |
| `_Sidebar.md` | navigation at the side of every page |

After a change:

```bash
python3 scripts/order.py       # brings the generated parts up to date
./conjure check                # finds broken links
scripts/sync-wiki.sh           # shows what would change in the live wiki
scripts/sync-wiki.sh --push    # publishes it
```

The script does not overwrite edits made on github.com: it stops until they have been brought into this directory.

Pages link to each other without the file extension, for example `[Categories](Project-Categories)`.
