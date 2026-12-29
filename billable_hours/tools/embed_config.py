#!/usr/bin/env python3
"""Embeds config/config.html into src/pkjs/config_page.js as a JS string.

Run after every change to config.html:  python3 tools/embed_config.py
"""
import json
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
html = (root / "config" / "config.html").read_text(encoding="utf-8")
gas = (root / "backup" / "google_sheets_backup.gs").read_text(encoding="utf-8")
# The Google Apps Script is shown on the page so it can be copied from the phone
html = html.replace("/*__GAS__*/''", json.dumps(gas).replace("</", "<\\/"))
out = root / "src" / "pkjs" / "config_page.js"
out.write_text(
    "// GENERATED from config/config.html by tools/embed_config.py - do not edit by hand\n"
    "module.exports = " + json.dumps(html, ensure_ascii=True) + ";\n",
    encoding="utf-8",
)
print(f"wrote {out} ({len(html)} chars)")
