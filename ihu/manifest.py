"""app.conf, read: the settings this app's build and its manifest are made from.

The manifest itself is written by tools/ihu-manifest.py (from SPAppstore), which is the
layout Homebrew checks."""

import os

NAME_LANGS = ("ARABIC BULGARIAN CHINESE_SIMPLIFIED CHINESE_TRADITIONAL CHINESE_MANDARIN CZECH DANISH DUTCH ENG_AU ENG_UK "
              "ENG_US ESTONIAN FINNISH FLEMISH FRENCH_CA FRENCH_EU GERMAN GREEK HUNGARIAN ITALIAN JAPANESE KOREAN LATVIAN "
              "LITHUANIAN NORWEGIAN POLISH PORT_BR PORT_EU ROMANIAN RUSSIAN SLOVAK SLOVENE SPANISH_EU SPANISH_US SWEDISH "
              "THAI TURKISH").split()
# the section names a unit's own packages use, spelt as they spell them
TTS_LANGS = ("ARABIC CHINESE_SIMPLIED CHINESE_TRADITIONAL DANISH DUTCH ENG_AU ENG_UK ENG_US FINNISH FLEMMISH FRENCH_CA "
             "FRENCH_EU GERMAN ITALIAN JAPANESE KOREAN PORT_BR PORT_EU RUSSIAN SPANISH_EU SPANISH_US SWEDISH").split()


def read_conf(path):
    """the settings in app.conf, {name: text}"""
    conf = {}
    for ln in open(path, encoding="utf-8"):
        ln = ln.split(";", 1)[0]
        if "=" in ln:
            k, v = ln.split("=", 1)
            conf[k.strip()] = v.strip()
    return conf
