# AUR package: kansio-git

Builds Kansio from the latest commit on GitHub.

## Publishing (first time)

1. Make an account on https://aur.archlinux.org and add your SSH public key to it.
2. Clone the (still empty) package repo and add these files:
   ```sh
   git clone ssh://aur@aur.archlinux.org/kansio-git.git
   cp PKGBUILD .SRCINFO kansio-git/
   cd kansio-git
   makepkg -si                      # test that it builds and installs
   makepkg --printsrcinfo > .SRCINFO
   git add PKGBUILD .SRCINFO
   git commit -m "Initial upload: kansio-git"
   git push
   ```

## Updating

A `-git` package rebuilds from the newest commit on every install, so it only needs a new
upload when the PKGBUILD itself changes (dependencies, build steps). Then bump `pkgrel`,
run `makepkg --printsrcinfo > .SRCINFO`, commit and push.
