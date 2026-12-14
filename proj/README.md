# mygit — a minimal version control system in C

A working, educational clone of Git's core idea: content-addressable
storage + hash-linked commits (a simplified Merkle DAG).

## Build

Run these commands from the `proj` directory (the one containing `src`).

### Windows PowerShell
```
gcc -Wall -o mygit.exe .\src\mygit.c .\src\sha1.c
```

### Linux / macOS / Bash
```
gcc -Wall -o mygit src/mygit.c src/sha1.c
```

## Try it (Windows PowerShell)

From the `proj` directory, run:
```powershell
New-Item -ItemType Directory myproject
Set-Location myproject
..\mygit.exe init
echo "hello" > a.txt
$addOutput = ..\mygit.exe add a.txt
$blobHash = [regex]::Match($addOutput, '[0-9a-f]{40}').Value
..\mygit.exe commit -m "first commit"
..\mygit.exe log
..\mygit.exe cat-file $blobHash
```

`mygit add` prints the blob hash; the PowerShell commands above capture it
and pass it to `cat-file`. Replace `mygit.exe` with `mygit` when using the
Linux / macOS build.

## Try it (Linux / macOS / Bash)
From the `proj` directory, run:
```sh
mkdir myproject && cd myproject
../mygit init
echo "hello" > a.txt
../mygit add a.txt
../mygit commit -m "first commit"
../mygit log
```

## How it works
- `mygit add <file>` hashes the file's contents (SHA-1) and stores it
  as a "blob" object under `.mygit/objects/<first2>/<rest38>`, then
  records `<hash> <filename>` in `.mygit/index` (the staging area).
- `mygit commit -m "msg"` builds a text "commit" object containing the
  parent commit's hash, a timestamp, the message, and the list of
  staged blob hashes — then stores *that* as an object too, and points
  `.mygit/HEAD` at its hash.
- Because each commit embeds its parent's hash, the commits form a
  hash-linked chain: changing anything in an old commit would change
  its hash, which would change every commit hash after it. That's the
  same tamper-evidence property real Git relies on.
- `mygit log` just walks HEAD -> parent -> parent -> ... printing each
  commit.
- Objects are deduplicated automatically: if two commits stage
  identical file content, they store (and hash) the exact same blob
  only once — free, content-based deduplication.

## Where to take it next (natural extensions)
- Multiple files per commit already works — try staging 2-3 files.
- Add `mygit checkout <hash>` to restore files from a past commit.
- Add `mygit diff <hash1> <hash2>` (line-based diff between two blobs).
- Replace the flat commit "files:" list with real tree objects
  (directories as their own hashed objects) to support subfolders.
- Add zlib compression on stored objects (real Git does this).
