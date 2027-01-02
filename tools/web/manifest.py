"""Describes a firmware file for the website's installer: manifest.py FILE VERSION"""
import hashlib
import json
import sys

image = open(sys.argv[1], "rb").read()
print(json.dumps({"version": sys.argv[2], "size": len(image), "sha256": hashlib.sha256(image).hexdigest()}))
