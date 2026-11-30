# AP Git Simulator
An in-memory Git and shell file system simulator written in C++ using object-oriented design.

## Build & Run
```bash
g++ -Wall -Wextra main.cpp FileSystem.cpp Repository.cpp -o git_sim
./git_sim
```

## Supported Commands
### Shell Commands
- `pwd`, `ls`, `mkdir <DIR>`, `cd <PATH>`
- `touch <FILE>`, `echo "<TEXT>" > <FILE>`, `echo "<TEXT>" >> <FILE>`
- `cat <FILE>`, `rm <FILE>`, `exit`

### Core Git Commands
- `git config user.name "<NAME>"` / `git config user.email "<EMAIL>"`
- `git init`
- `git add <FILE>` / `git add .`
- `git reset <FILE>`
- `git commit -m "<MESSAGE>"`
- `git status`
- `git log`

### Branching, Diff & Merge
- `git branch`, `git branch <BRANCH>`, `git branch -d <BRANCH>`
- `git checkout <BRANCH | COMMIT_ID>`
- `git diff <FILE>`
- `git merge <BRANCH>` (supports up-to-date, fast-forward, three-way auto-merge, content/add-add/modify-delete conflicts)

### Resolving Merge Conflicts
1. Inspect conflicted files with `git status` and `cat <FILE>`.
2. Edit or remove conflicted files using `echo` or `rm`.
3. Mark conflicts resolved using `git add <FILE>` or `git add .`.
4. Complete the two-parent merge commit using `git commit -m "<MESSAGE>"`.