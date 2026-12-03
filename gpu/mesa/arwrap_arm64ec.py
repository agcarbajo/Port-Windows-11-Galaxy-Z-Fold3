# Static-library wrapper for the Mesa ARM64EC cross build (copy of the topaz tools/ci/arwrap.py with /MACHINE:ARM64EC).
# Meson calls it GNU-ar style ("csr out.a objs..."); any /MACHINE: it passes is replaced.
import subprocess
import sys

args = sys.argv[1:]
if len(args) >= 2 and args[0].isalpha() and set(args[0]) <= set('crsuqTD'):
    out, members = args[1], args[2:]
    args = ['/OUT:' + out] + members
args = [a for a in args if not a.upper().startswith('/MACHINE:')]
sys.exit(subprocess.call(['llvm-lib', '/NOLOGO', '/MACHINE:ARM64EC'] + args))
