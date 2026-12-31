# Things to do for a release build

- Verify the overlays to make sure the latest changes are included in them
- Make sure all overlays have small file sizes, otherwise run `optimize_all_overlays.bat`
- Update `README.md` in the root with the latest changes so it's up-to-date with the latest build
- Check the FAQ in the manual (`documentation/manual/pages/faq.adoc`) to see if it needs updating or appending
- Make sure any changes or additions to keys are added to the manual too (`controls.adoc` and `shortcuts.adoc`)
- If you edit or create new text files in documentation, run **TAB to Spaces** in Notepad++ on them to make sure they also look good in lesser text editors such as Notepad
- Perform the same **TAB to Spaces** treatment to the `config.ini file` if it has been altered
- Update the user manual in `documentation/manual`, run `make docs` and commit the new PDF
- If there were changes to the standard driver, consider if the demo songs could benefit from this (such as the description labels) and update them all accordingly if so
