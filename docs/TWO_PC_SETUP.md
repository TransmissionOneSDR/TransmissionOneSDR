# Working on two PCs with a shared git remote

A bare git repository (`Transmission-One-SDR.git`) lives on the main PC in `Documents\DO-NOT-DELETE\git-shared\`. Both PCs push to it and pull from it. Only that folder is shared on the network, never the working copy and never the `build` folder.

This PC is called `BEAST` (check Settings > System > About > Device name if unsure); replace `MAINPC` below with that name.

## One-time, on the main PC (yours to do - these are Windows settings)
1. Settings > Network & internet > Advanced network settings > Advanced sharing settings: on your **Private** network turn on Network discovery and File and printer sharing. (If the network shows as Public, change it to Private first.)
2. File Explorer: right-click `Documents\DO-NOT-DELETE\git-shared` > Properties > Sharing > Advanced Sharing > tick "Share this folder", share name `git-shared`, Permissions > give your own account **Full Control**. Share ONLY this folder.
3. The main PC's working repo already has the remote (it is called `shared`) and `master` is pushed. Nothing else to do there.

## One-time, on the second PC (Git Bash or PowerShell)
```
git config --global --add safe.directory "%(prefix)///MAINPC/git-shared/Transmission-One-SDR.git"
git clone //MAINPC/git-shared/Transmission-One-SDR.git HL2-Controller-CPP23
cd HL2-Controller-CPP23
git remote rename origin shared
git config user.name  "68CT080"
git config user.email "68CT080@users.noreply.github.com"
```
(The `safe.directory` line stops Git refusing a repository owned by another Windows account. If the second PC asks for a login, use the main PC's Windows username and password, or sign in to the same Microsoft account.)

Then build it there as usual (it needs its own `build` folder and vcpkg install - see README build instructions).

## Daily routine (the same on both PCs, from the repo folder)
Start of a session - get the other PC's work:
```
git pull shared master
```
End of a session - send yours:
```
git add -A
git commit -m "what you did"
git push shared master
```

## Rules that avoid trouble
- Work on **one PC at a time**. Always `pull` before you start and `push` before you switch PCs.
- If `push` says "rejected (non-fast-forward)", the other PC pushed first: run `git pull shared master`, rebuild if files changed, then push again.
- If `pull` reports a merge conflict, stop and ask Claude to resolve it; do not force-push.
- Never `git push --force` to `shared`.
- Do not copy `build\`, `_CPack_Packages\` or installers between PCs; each PC builds its own.
- Settings and radio data (registry, `%APPDATA%`) are per PC and are not part of the repo.
- The installer is built on whichever PC you choose; copy the finished `.exe` across with a normal file copy if you want the same one on both.

## Existing backups still apply
`git backup` (USB stick as D:) still writes `D:\Backups\HL2-Controller-CPP23.bundle`. The shared remote is an extra copy, not a replacement; it is on the same PC's disk as the working copy, so keep the USB backup too.
