# Publishing IRONWAVE on GitHub

This guide takes you from the local project folder to a public GitHub repository where
**anyone can download and play IRONWAVE** — no GitHub account, compiler, or terminal needed
for players — plus an optional landing page, automatic release builds, and CI.

It is written for a first-time publisher: every command can be copy-pasted in order.

> **Paths in this guide.** The project lives at `/home/rafay/Projects/ironwave`. Replace
> `YOUR_GITHUB_USERNAME` with your GitHub username; on the current development machine the
> logged-in `gh` account is **`abdul-rafay-mirza`**, so the repository URL used throughout is
> `https://github.com/abdul-rafay-mirza/ironwave`.

---

## TL;DR — the quick path

If `gh` is installed and logged in, the whole publish is five commands:

```bash
cd /home/rafay/Projects/ironwave

# 1. (one time) install + log in to GitHub CLI on Arch/CachyOS
#    sudo pacman -S github-cli && gh auth login

# 2. create the local repository and first commit
git init -b main
git add .
git commit -m "IRONWAVE v1.0.0"

# 3. create the public GitHub repository and push
gh repo create ironwave --public --source=. --remote=origin --push

# 4. tag the release — this triggers the Release workflow (or see the manual
#    `gh release create` alternative in section 6)
git tag -a v1.0.0 -m "IRONWAVE v1.0.0"
git push origin v1.0.0
```

Then, in the browser:

1. Open `https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases` and confirm the
   **v1.0.0** release has `IRONWAVE-windows-x86_64.zip`, `IRONWAVE-x86_64.flatpak`,
   `IRONWAVE-linux-x86_64.tar.gz` and `SHA256SUMS.txt` attached
   (Actions tab → **Release** workflow shows progress).
2. **Settings → Pages → Build and deployment → Source: GitHub Actions** to publish the
   landing page from `site/` at `https://YOUR_GITHUB_USERNAME.github.io/ironwave/` and the
   browser (WebAssembly) build at `https://YOUR_GITHUB_USERNAME.github.io/ironwave/play/`.
3. Send players to the **Releases** page or the landing page. Done.

The rest of this document explains each step, the manual alternatives, and troubleshooting.

---

## 1. What gets published where

GitHub hosts three different things for IRONWAVE. Keeping them straight avoids the most
common beginner mistake (committing build outputs to git).

| Where | What lives there | Who uses it |
|---|---|---|
| **Git repository** (branch `main`) | Source code (`src/`), original assets (`assets/`), generators (`tools/`), packaging scripts (`packaging/`), docs, `site/`, `.github/` | Developers, contributors, CI |
| **GitHub Releases** (e.g. tag `v1.0.0`) | Downloadable binaries: `IRONWAVE-windows-x86_64.zip`, `IRONWAVE-x86_64.flatpak`, `IRONWAVE-linux-x86_64.tar.gz`, `SHA256SUMS.txt` | **Players** — this is what non-technical users download |
| **GitHub Pages** (`site/` + `web/build/`) | The static landing page with automatic download buttons at `/`, plus the playable WebAssembly browser build at `/play/` | Players who prefer a normal web page or want to try the game instantly in a browser |
| **Actions artifacts** | Intermediate outputs of each workflow run (kept 90 days by default) | Maintainers testing builds before tagging a release |

**Release assets are not stored in git.** The files in `dist/` and `build/` are produced
locally by the packaging scripts and on GitHub's servers by the Release workflow; they are
attached to the Release, not committed. Never `git add` them.

Release asset names (keep these exact names — the landing page and the "latest download"
links depend on them):

| File | Built by | Contents |
|---|---|---|
| `IRONWAVE-windows-x86_64.zip` | `packaging/build_windows.sh` (locally) or the `windows` CI job | `IRONWAVE/IRONWAVE.exe`, `IRONWAVE/README.txt`, `IRONWAVE/LICENSE.txt`, `IRONWAVE/assets/…` |
| `IRONWAVE-x86_64.flatpak` | `packaging/build_flatpak.sh` (locally) or the `flatpak` CI job | Single-file Flatpak bundle of `io.github.ironwave.IRONWAVE` (KDE runtime `org.kde.Platform//6.11`) |
| `IRONWAVE-linux-x86_64.tar.gz` | The `linux-native` CI job | `IRONWAVE/ironwave` (static raylib), `IRONWAVE/run.sh`, `IRONWAVE/assets/…`, README, LICENSE |
| `SHA256SUMS.txt` | The `release` CI job (or you, manually) | SHA-256 checksums of the three packages above |

---

## 2. Before you start (pre-flight checklist)

Run these checks from `/home/rafay/Projects/ironwave` before creating the repository.

### 2.1 Tools and accounts

| Need | Check | If missing |
|---|---|---|
| GitHub account | <https://github.com/signup> | Create one (free) |
| `git` | `git --version` | Arch/CachyOS: `sudo pacman -S git`; Debian/Ubuntu: `sudo apt install git` |
| GitHub CLI `gh` (recommended) | `gh --version` | Arch/CachyOS: `sudo pacman -S github-cli` (see section 3) |
| Logged in to `gh` | `gh auth status` | `gh auth login` (see section 3) |
| Git identity | `git config user.name` and `git config user.email` | `git config --global user.name "Your Name"` and `git config --global user.email "you@example.com"` |

On the current machine, `gh auth status` already shows the account **`abdul-rafay-mirza`**
with the `repo`, `workflow`, `read:org` and `gist` scopes, and the git identity is already set
(`abdul-rafay-mirza` / a GitHub noreply address). You can skip 2.1's setup steps here.

### 2.2 Make sure build outputs are ignored

`git add .` adds everything that is not ignored, so `.gitignore` is your safety net. The
repository must ignore build and packaging outputs — only source, scripts, assets and docs
belong in git.

The repository's `.gitignore` already ignores all build, packaging and cache outputs:

```gitignore
build/  dist/  web/build/  tests/out/  screenshots/
packaging/flatpak/.builddir/  packaging/flatpak/.flatpak-builder/  packaging/flatpak/.repo/
packaging/windows/.build/  packaging/arch/.build/  packaging/arch/*.pkg.tar.zst
packaging/vendor/            # ~51 MB raylib source cache (scripts re-download it)
ironwave.sav  tools/__pycache__/  *.pyc  *.o  *.part  *.log
```

Once you have run `git init -b main` (Path A, step 2), check with:

```bash
git check-ignore -v dist/IRONWAVE-windows-x86_64.zip packaging/windows/.build \
  packaging/flatpak/.repo packaging/vendor/raylib-6.2.tar.gz 2>/dev/null
```

Each path should be printed together with the `.gitignore` rule that matches it. If
`dist/` or a build folder is **not** ignored, do not run `git add .` until you add the
missing rules: `packaging/windows/.build/` contains a full extracted raylib source tree,
`packaging/flatpak/.repo/` contains the OSTree build repository, and `dist/` contains
multi-megabyte packages.

About `packaging/vendor/`: it holds the raylib 6.2 source tarball (`raylib-6.2.tar.gz`,
~51 MB, SHA-256 `df7a1312…b5ee`). It is **deliberately gitignored** to keep the repository
small. Everything that needs it fetches it automatically:

- `packaging/build_windows.sh` and `packaging/build_flatpak.sh` download it locally when it
  is missing (the manifest references it as `../vendor/raylib-6.2.tar.gz`);
- the Release workflow's `vendor-raylib` job downloads and SHA-256-verifies it on the runner
  and hands it to the `flatpak` build container.

What **must** be committed (do not ignore these):

- `packaging/windows/ironwave.rc`, `ironwave.ico`, `ironwave.manifest`, `README.txt` — used by
  the Windows cross-build.
- `packaging/flatpak/io.github.ironwave.IRONWAVE.yml` (+ `.desktop`, `.metainfo.xml`) — the
  Flatpak manifest and metadata.
- `web/shell.html`, `web/vendor/` and `web/build.sh` — the WebAssembly browser build.
- `LICENSE`, `THIRD_PARTY_NOTICES.md`, `.gitattributes`, `.github/`, `site/`.

### 2.3 Optional: produce the packages locally first

You can skip this and let GitHub Actions build everything, but building locally first lets
you smoke-test the downloads you are about to publish:

```bash
packaging/build_windows.sh     # -> dist/IRONWAVE-windows-x86_64.zip
packaging/build_flatpak.sh     # -> dist/IRONWAVE-x86_64.flatpak
```

See `packaging/README.md` (if present) for packaging requirements and details. `dist/` is
ignored by git; these files are only for local testing or for a manual `gh release create`
upload (section 6.3).

---

## 3. Prerequisites in detail

### 3.1 GitHub account

Sign up at <https://github.com/signup> if you do not have an account. Pick a username — it
becomes part of your repository and Pages URLs (`https://<username>.github.io/ironwave/`).

### 3.2 Git

```bash
git --version
```

On **Arch / CachyOS**: `sudo pacman -S git`.
On Debian/Ubuntu: `sudo apt install git`. On Fedora: `sudo dnf install git`.

Git needs to know who authored commits. Your global identity is usually already set; check:

```bash
git config user.name
git config user.email
```

If both print nothing, set them once (use the e-mail tied to your GitHub account, or your
GitHub noreply address, so commits are linked to your profile):

```bash
git config --global user.name "Your Name"
git config --global user.email "you@example.com"
```

### 3.3 GitHub CLI (`gh`) — optional but recommended

`gh` creates the repository, pushes it, and can upload releases, all without leaving the
terminal.

**Install on Arch / CachyOS:**

```bash
sudo pacman -S github-cli
```

(Debian/Ubuntu: `sudo apt install gh` after adding GitHub's apt repo; Fedora:
`sudo dnf install gh`; other systems: <https://github.com/cli/cli#installation>.)

**Log in:**

```bash
gh auth login
```

Answer the prompts:

1. **What account do you want to log into?** → `GitHub.com`
2. **What is your preferred protocol for Git operations?** → `HTTPS`
3. **Authenticate Git with your GitHub credentials?** → `Yes`
4. **How would you like to authenticate GitHub CLI?** → `Login with a web browser`, then
   press Enter, copy the one-time code shown in the terminal into the browser page that
   opens, and authorize.

**Verify:**

```bash
gh auth status
```

Expected output looks like:

```
github.com
  ✓ Logged in to github.com account abdul-rafay-mirza (/home/rafay/.config/gh/hosts.yml)
  - Active account: true
  - Git operations protocol: https
  - Token scopes: 'gist', 'read:org', 'repo', 'workflow'
```

The `workflow` scope matters: without it, GitHub rejects pushes that add or change files in
`.github/workflows/`. If your token lacks it (or you see a "refusing to allow ... to create or
update workflow" error later), run:

```bash
gh auth refresh -h github.com -s workflow
```

> Do not share your token. `gh auth login` stores it in your user config; never paste it into
> files, commits, or chat.

---

## 4. Path A — GitHub CLI (recommended)

This is the fastest and least error-prone route.

### Step 1 — Go to the project

```bash
cd /home/rafay/Projects/ironwave
```

### Step 2 — Create the local git repository

```bash
git init -b main
```

`-b main` names the initial branch `main` (GitHub's default). If you already ran `git init`
and got `master`, run `git branch -M main`.

### Step 3 — Review exactly what will be committed

```bash
git status --short
```

You should see only source/docs/packaging files, plus your new publishing kit (`LICENSE`,
`THIRD_PARTY_NOTICES.md`, `.gitattributes`, `.github/`, `site/`, `docs/PUBLISHING.md`).
**`dist/`, `build/`, `ironwave.sav`, `screenshots/`, and `packaging/**/.build` must not
appear.** If `dist/` or a build folder shows up, fix `.gitignore` first (section 2.2) and run
`git status --short` again.

### Step 4 — Stage and sanity-check

```bash
git add .
git status --short | head -n 40

# What are the biggest files you are about to commit?
git ls-files -z | xargs -0 du -h 2>/dev/null | sort -rh | head -n 10
```

Expected biggest files: the music tracks in `assets/audio/` (about 4.7 MB each) and the
prebuilt `web/vendor/libraylib.web.a` (~1.5 MB) — nothing close to GitHub's 100 MB per-file
limit. If `dist/`, `build/`, `packaging/vendor/`, `packaging/windows/.build/` or
`packaging/flatpak/.repo/` shows up, `.gitignore` needs fixing (`git rm -r --cached dist build
packaging/windows/.build packaging/flatpak/.repo packaging/vendor`).

### Step 5 — First commit

```bash
git commit -m "IRONWAVE v1.0.0"
```

### Step 6 — Create the public repository and push

```bash
gh repo create ironwave --public --source=. --remote=origin --push
```

This creates `https://github.com/YOUR_GITHUB_USERNAME/ironwave`, adds it as the `origin`
remote, and pushes `main`. If you want a different repository name (for example `ironwave` is
already taken by you or someone else), change the first argument (for example
`ironwave-game`) and use that name in the URLs below.

Useful extras for this command:

- Add a description at creation:
  `gh repo create ironwave --public --source=. --remote=origin --push --description "Top-down pixel-art arena wave shooter written in C with raylib"`
- Verify: `gh repo view --web` opens the new repository in your browser.

If the push fails because the remote already exists, see section 11.

### Step 7 — Set repository details

Use the web UI as described in section 8 (description, topics, Issues, Pages), or the
equivalent CLI commands:

```bash
gh repo edit --description "Top-down pixel-art arena wave shooter written in C with raylib. Endless waves, 13 upgrades, 5 guns, a boss every 5th wave. Windows + Linux (Flatpak)." \
  --add-topic raylib --add-topic game --add-topic c --add-topic pixel-art \
  --add-topic twin-stick-shooter --add-topic roguelite --add-topic flatpak
gh repo edit --enable-issues
```

### Step 8 — Publish the first release

Tag a commit and push the tag — the included **Release** workflow builds every package and
creates the GitHub Release for you (section 10):

```bash
git tag -a v1.0.0 -m "IRONWAVE v1.0.0"
git push origin v1.0.0
```

Or create the release manually from the packages in `dist/` with `gh release create`
(section 6.3):

```bash
sha256sum dist/IRONWAVE-windows-x86_64.zip dist/IRONWAVE-x86_64.flatpak > dist/SHA256SUMS.txt
gh release create v1.0.0 \
  dist/IRONWAVE-windows-x86_64.zip \
  dist/IRONWAVE-x86_64.flatpak \
  dist/SHA256SUMS.txt \
  --title "IRONWAVE v1.0.0" \
  --notes-file .github/RELEASE_NOTES_v1.0.0.md
```

Both approaches are explained in section 6.

---

## 5. Path B — Web UI + `git remote` (no `gh` required)

Use this if you prefer the browser or do not want to install `gh`.

### Step 1 — Create an empty repository on GitHub

1. Go to <https://github.com/new>.
2. **Owner**: your account. **Repository name**: `ironwave`.
3. **Public** (required for free GitHub Pages and so anyone can see the source).
4. **Do NOT** check "Add a README file", "Add .gitignore", or "Choose a license" — the
   project already has these. An initialized repository would make the first push conflict.
5. Click **Create repository**.

You now have an empty repository page showing the "…or push an existing repository from the
command line" instructions.

### Step 2 — Initialize and commit locally

```bash
cd /home/rafay/Projects/ironwave
git init -b main
git add .
git commit -m "IRONWAVE v1.0.0"
```

(Review `.gitignore` and `git status --short` first, as in Path A steps 3–4.)

### Step 3 — Add the remote

**HTTPS (easiest):**

```bash
git remote add origin https://github.com/YOUR_GITHUB_USERNAME/ironwave.git
```

When you push, Git asks for a username and password:

- **Username**: your GitHub username.
- **Password**: a **Personal Access Token (PAT)** — *not* your GitHub account password
  (GitHub no longer accepts account passwords for git over HTTPS).

Create a PAT at **GitHub → Settings → Developer settings → Personal access tokens →
Tokens (classic) → Generate new token (classic)**: give it a note, an expiry, and tick the
**`repo`** scope (and **`workflow`** if you will push changes to `.github/workflows/`).
Copy the token when shown (it is only displayed once) and paste it as the password.
Alternatively, use a **fine-grained token** limited to the `ironwave` repository with
"Contents: Read and write" and "Workflows: Read and write" permissions.

To avoid typing the token every time, let Git remember it (or, if `gh` is installed, run
`gh auth setup-git` once):

```bash
git config --global credential.helper store   # stores it in ~/.git-credentials (plain text)
```

**SSH (if you already use SSH keys):**

```bash
git remote add origin git@github.com:YOUR_GITHUB_USERNAME/ironwave.git
```

If you do not have a key yet: `ssh-keygen -t ed25519 -C "you@example.com"`, then add
`~/.ssh/id_ed25519.pub` under **GitHub → Settings → SSH and GPG keys → New SSH key**, and test
with `ssh -T git@github.com` (expect a "successfully authenticated" message).

### Step 4 — Push

```bash
git push -u origin main
```

`-u` remembers `origin/main` so later pushes are just `git push`.

If you get `error: src refspec main does not match any`, you have not committed yet (or your
branch is called `master` — fix with `git branch -M main`). If you get `remote: Repository not
found`, check the username/repository spelling in `git remote -v` and that you created the
repo under the same account.

### Step 5 — Continue with releases

Create the release through the web UI (section 6.4), or push a tag to let the Release workflow
build and publish it:

```bash
git tag -a v1.0.0 -m "IRONWAVE v1.0.0"
git push origin v1.0.0
```

---

## 6. Making the game downloadable and playable: GitHub Releases

A **Release** is a tagged snapshot of the repository with files attached. The Releases page
is the one URL you give to players:

```
https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest
```

`/releases/latest` always redirects to the newest published (non-draft, non-prerelease)
release, and files with a fixed name can be linked directly:

```
https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-windows-x86_64.zip
https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-x86_64.flatpak
https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-linux-x86_64.tar.gz
https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/SHA256SUMS.txt
```

Those "latest/download" URLs only work once a release exists with assets of exactly those
names.

### 6.1 What a good release contains

- **Tag**: `v1.0.0` (and every later release `v1.0.1`, `v1.1.0`, `v2.0.0`, … — always `v` +
  numbers so the `v*` workflow trigger and the landing page's "latest" lookup behave
  predictably).
- **Title**: `IRONWAVE v1.0.0`.
- **Notes**: what the game is, the download table, how to run each file, controls, known
  issues. A ready-to-paste file is included at
  [`.github/RELEASE_NOTES_v1.0.0.md`](../.github/RELEASE_NOTES_v1.0.0.md).
- **Assets**:
  - `IRONWAVE-windows-x86_64.zip`
  - `IRONWAVE-x86_64.flatpak`
  - `IRONWAVE-linux-x86_64.tar.gz`
  - `SHA256SUMS.txt`

### 6.2 Option A — automatic (recommended): push a tag

```bash
cd /home/rafay/Projects/ironwave
git tag -a v1.0.0 -m "IRONWAVE v1.0.0"
git push origin v1.0.0
```

Pushing the tag starts the **Release** workflow (`.github/workflows/release.yml`), which:

1. builds the Linux native tarball, the Windows zip and the Flatpak bundle,
2. creates `SHA256SUMS.txt`,
3. creates the GitHub Release `v1.0.0` and attaches the four files.

Watch it under **Actions → Release**. When the run is green, open the **Releases** page and
check the four assets are listed.

To re-run for the same tag (for example after fixing a packaging problem): **Actions →
Release → Run workflow**, then choose the tag under "Use workflow from" (or type `v1.0.0` in
the `tag` input if you start it from `main`). Re-running updates the existing release and
replaces assets with the same filenames.

### 6.3 Option B — manual with `gh` (uses your local `dist/` packages)

Useful if Actions are unavailable, or if you built the packages locally with the packaging
scripts and want to upload exactly those files. Requirements: the files exist in `dist/`, you
are logged in with `gh`, and you have pushed at least one commit to the repository.

```bash
cd /home/rafay/Projects/ironwave

# 1. Checksums for the files you are uploading
(cd dist && sha256sum IRONWAVE-windows-x86_64.zip IRONWAVE-x86_64.flatpak > SHA256SUMS.txt)
# (add IRONWAVE-linux-x86_64.tar.gz to the sha256sum command if you also built the tarball)

# 2. Create the release; this also creates and pushes the tag (at your default branch head)
gh release create v1.0.0 \
  dist/IRONWAVE-windows-x86_64.zip \
  dist/IRONWAVE-x86_64.flatpak \
  dist/SHA256SUMS.txt \
  --title "IRONWAVE v1.0.0" \
  --notes-file .github/RELEASE_NOTES_v1.0.0.md
```

Notes:

- The tag is created on the remote at the tip of your default branch. Make sure your latest
  commits are pushed first (`git push origin main`).
- If you also built the portable Linux tarball, add `dist/IRONWAVE-linux-x86_64.tar.gz` to
  the file list.
- Later, to add or replace an asset on an existing release:
  `gh release upload v1.0.0 dist/IRONWAVE-x86_64.flatpak --clobber`.
- To list releases: `gh release list`; to open the release page: `gh release view v1.0.0 --web`.

### 6.4 Option C — manual in the web UI

1. Open `https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases`.
2. Click **Draft a new release**.
3. **Choose a tag** → type `v1.0.0` → **Create new tag: v1.0.0 on publish** (target: `main`).
4. **Release title**: `IRONWAVE v1.0.0`.
5. **Describe this release**: paste the contents of `.github/RELEASE_NOTES_v1.0.0.md`
   (or write your own summary and click **Generate release notes** to append a commit list).
6. Drag and drop `dist/IRONWAVE-windows-x86_64.zip`, `dist/IRONWAVE-x86_64.flatpak`
   (and the Linux tarball if you have it) into the "Attach binaries" box. Attach
   `dist/SHA256SUMS.txt` too.
7. Leave **Set as the latest release** checked (or "pre-release" if it is a test build).
8. Click **Publish release**.

If you use the web UI, you do not need to push the tag yourself — publishing the release
creates it. (The tag push trigger only fires for tags pushed to the repository, so creating a
release from the UI will *not* re-run the Release workflow. To trigger the workflow on an
existing tag later, use **Actions → Release → Run workflow** here.)

### 6.5 Checksums (`SHA256SUMS.txt`)

Checksums let players confirm that a download is complete and unmodified.

Generate them in the same folder as the packages:

```bash
cd dist
sha256sum IRONWAVE-windows-x86_64.zip IRONWAVE-x86_64.flatpak IRONWAVE-linux-x86_64.tar.gz > SHA256SUMS.txt
cat SHA256SUMS.txt
```

(If a package was not built, list only the files that exist; the workflow generates the file
automatically with `sha256sum IRONWAVE-*` for whichever packages were built.)

Player instructions:

```bash
# Linux: put the packages and SHA256SUMS.txt in one folder, then:
sha256sum -c SHA256SUMS.txt
# every line should end with ": OK"
```

```powershell
# Windows PowerShell:
Get-FileHash .\IRONWAVE-windows-x86_64.zip -Algorithm SHA256
# compare the hash with the line for the zip in SHA256SUMS.txt
```

Players who use `gh` can download and verify everything in one step:

```bash
gh release download v1.0.0 --repo YOUR_GITHUB_USERNAME/ironwave
sha256sum -c SHA256SUMS.txt
```

### 6.6 Release upload limits

Each release asset can be up to 2 GiB (GitHub's limit); IRONWAVE's packages are a few
megabytes each. There is no practical limit on total release size. This is completely separate
from git's 100 MB per-file limit — another reason binaries belong in Releases, not in
commits.

---

## 7. How players install and play IRONWAVE

Copy-paste-ready instructions for your release notes, README or landing page.

### Windows 10/11 (64-bit)

1. Download `IRONWAVE-windows-x86_64.zip`.
2. Right-click the zip → **Extract All…** and pick a folder (for example
   `Documents\IRONWAVE`). Do not run the game from inside the zip preview.
3. Open the extracted `IRONWAVE` folder and double-click **`IRONWAVE.exe`**.
4. Keep the `assets` folder next to `IRONWAVE.exe` — it contains the sprites and audio. If
   you move the game, move the whole folder.

Notes: no installer is needed; Windows 10/11 64-bit with OpenGL 3.3 drivers. The executable
is not code-signed, so SmartScreen may show "Windows protected your PC" — **More info → Run
anyway**. High scores are saved to `%APPDATA%\IRONWAVE\ironwave.sav`. `README.txt` inside the
zip repeats controls, audio and troubleshooting tips.

### Linux — Flatpak (recommended)

1. Install Flatpak if needed: Arch/CachyOS `sudo pacman -S flatpak`; Debian/Ubuntu
   `sudo apt install flatpak`; Fedora `sudo dnf install flatpak`.
2. Download `IRONWAVE-x86_64.flatpak`.
3. Install the bundle for your user:

   ```bash
   flatpak install --user ./IRONWAVE-x86_64.flatpak
   ```

   The bundle pulls its runtime (`org.kde.Platform//6.11`) from Flathub if it is not already
   installed. If Flatpak reports that it cannot find the runtime, add Flathub once and retry:

   ```bash
   flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
   flatpak install --user ./IRONWAVE-x86_64.flatpak
   ```

4. Launch **IRONWAVE** from your application launcher (KDE Menu, GNOME overview, …), or:

   ```bash
   flatpak run io.github.ironwave.IRONWAVE
   ```

Other useful commands:

```bash
flatpak list --app | grep -i ironwave                  # confirm installation
flatpak update io.github.ironwave.IRONWAVE             # update when a new bundle is installed
flatpak uninstall --user io.github.ironwave.IRONWAVE   # remove
```

On KDE, you can also open the downloaded `.flatpak` file directly with Discover. The bundle
works on Wayland and X11 (via XWayland).

### Linux — portable tarball (advanced)

```bash
tar xzf IRONWAVE-linux-x86_64.tar.gz
cd IRONWAVE
./run.sh
```

The tarball contains a binary with raylib statically linked, but it still uses your system's
glibc, OpenGL and X11 libraries. It is built on the latest Ubuntu runner, so it may refuse to
start on older distributions with an error like `GLIBC_2.xx not found`; in that case use the
Flatpak (or build from source). Keep the `assets` folder next to the `ironwave` binary.

### Building from source (any Linux, or Windows with MSYS2/MinGW)

```bash
git clone https://github.com/YOUR_GITHUB_USERNAME/ironwave.git
cd ironwave
make && ./run.sh
```

Requirements: a C11 compiler, `make`, `pkg-config` and **raylib 6.x** (the `raylib.pc`
pkg-config file must be discoverable). `make` builds `build/ironwave`; `./run.sh` launches it
from the project root so `assets/` is found. Useful targets: `make run`, `make clean`,
`make verify-audio`, `make verify-sprites`.

### Arch / CachyOS package (optional)

`packaging/build_arch.sh` builds a native Arch package from `packaging/arch/PKGBUILD` plus a
repo snapshot (`dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst`, installed with
`sudo pacman -U dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst`). See `packaging/README.md` for
details. This is optional and independent of GitHub Releases; the package is not built by CI.

---

## 8. Repository settings ("About" panel and features)

After the first push, open `https://github.com/YOUR_GITHUB_USERNAME/ironwave` and click the
gear icon next to **About** (right sidebar).

**Description:**

```
Top-down pixel-art arena wave shooter written in C with raylib. Endless waves, 13 upgrades, 5 guns, a boss every 5th wave. Windows + Linux (Flatpak).
```

**Website:** your Pages URL, e.g. `https://YOUR_GITHUB_USERNAME.github.io/ironwave/`
(available after section 9).

**Topics** (comma-separated; these are GitHub's discovery tags):

```
raylib, game, c, pixel-art, twin-stick-shooter, roguelite, flatpak
```

Optional extra topics: `arena-shooter`, `c11`, `linux`, `windows`, `indie-game`, `open-source`,
`synthwave`.

**In the same dialog:**

- ✅ **Issues** — lets players report bugs (the `.github/ISSUE_TEMPLATE/` forms are used
  automatically).
- Optional: **Discussions** for a community forum, **Preserve this repository** if you want
  it archived in the Arctic Code Vault.
- ❌ Wikis / Projects are not needed (README and docs cover everything).

Then verify:

- **README**: the file `README.md` at the repository root renders on the repo home page.
  The lead maintains it; integrate a **Download** section that links to
  `/releases/latest` (see section 12.2 for ready-made snippets).
- **License**: with `LICENSE` (MIT) at the root, GitHub's repository sidebar shows
  "MIT license" and links to it.
- **Releases**: once a release is published, it appears in the right sidebar under
  "Releases" with the "Latest" badge.
- **Social preview** (optional, section 12.1).
- **Features**: Settings → General → Features: Issues on, everything else optional.

Remember the split: the **source code** is public in the repository for developers, while
**release binaries** are what non-technical players download. Point players at
`/releases/latest` or the Pages site, not at the "Code → Download ZIP" button (that downloads
source, which has to be compiled).

---

## 9. GitHub Pages bonus — landing page + playable browser build

`site/` contains a static, dependency-free landing page (`index.html`, `style.css`,
`icon.png`) in the game's dark foundry style: features, controls, install steps, checksums and
**Download for Windows / Download for Linux (Flatpak)** buttons that automatically resolve to
the newest release's assets. The same Pages deployment publishes the WebAssembly browser
build at `/play/` and reveals a **Play in browser** button on the landing page when it is
available (details in 9.2 and 12.3).

### 9.1 How it finds your repository and the latest release

- On GitHub Pages (`https://<owner>.github.io/<repo>/`), the page reads `owner/repo` from the
  address bar automatically.
- While previewing locally (`file://` or `localhost`), it uses `FALLBACK_REPO` near the top of
  the inline `<script>` in `site/index.html` — currently `abdul-rafay-mirza/ironwave`. Edit
  that one line if your username or repository name is different. You can also preview
  against any repository by adding `?repo=owner/repo` to the URL.
- It calls `https://api.github.com/repos/<owner>/<repo>/releases/latest` (no token, no
  cookies, no trackers) and matches asset filenames:
  - `windows*.zip` → **Download for Windows**
  - `*.flatpak` → **Download for Linux (Flatpak)**
  - `linux*.tar.gz` → **Linux tarball (advanced)** link
  - `SHA256SUMS.txt` → **SHA-256 checksums** link
- Asset names shown in the install commands and checksum snippets update automatically.
- If there is no release yet, the API is rate-limited (60 requests/hour per IP for
  unauthenticated calls) or the browser is offline, the buttons fall back to plain links to
  `/releases/latest` — nothing breaks.
- **Play in browser**: the same workflow also builds the WebAssembly browser version with
  `web/build.sh` (Emscripten) and publishes `web/build/` at `/play/` next to the landing
  page. When `/play/index.html` exists, the page reveals a **Play in browser** button (and a
  "Play online" nav link) that opens `https://YOUR_GITHUB_USERNAME.github.io/ironwave/play/`.
  If the web build is missing or fails, the landing page is still deployed and the Play
  button stays hidden — nothing breaks.

### 9.2 Enable Pages (one-time)

1. Repository **Settings → Pages**.
2. Under **Build and deployment → Source**, choose **GitHub Actions**.
3. Push a commit that touches `site/`, `web/`, `src/`, `assets/` or `Makefile` (or run the
   **Deploy site (GitHub Pages)** workflow manually: **Actions → Deploy site (GitHub Pages) →
   Run workflow**).
4. Wait for the run to finish (about a minute or two, including the Emscripten build), then
   open `https://YOUR_GITHUB_USERNAME.github.io/ironwave/` (landing page) and
   `https://YOUR_GITHUB_USERNAME.github.io/ironwave/play/` (browser game).

The workflow is `.github/workflows/pages.yml`. It runs `./web/build.sh` with Emscripten
(`mymindstorm/setup-emsdk@v16`), copies `site/` into a staging folder, copies `web/build/`
into `_site/play/` if the web build succeeded, and uploads `_site/` as the Pages artifact.
`site/README.md` has a short version of these notes.

> **Why not "Deploy from a branch → main → /site"?** GitHub's branch deployment mode only
> offers the repository root (`/`) or `/docs` as the folder — `/site` is not available in
> that dropdown, and it would not build the WebAssembly game either. That is why this kit
> deploys through the Pages Actions workflow. Choose **Source: GitHub Actions**, not "Deploy
> from a branch".
>
> Note: GitHub Pages for a **private** repository requires a paid plan. Keep the repository
> public.

### 9.3 Test the page (and the browser game) locally before deploying

```bash
# Option 1: open the landing page file directly
xdg-open site/index.html

# Option 2 (closer to production): serve the folder
python3 -m http.server 8000 --directory site
# open http://localhost:8000/?repo=YOUR_GITHUB_USERNAME/ironwave
```

To preview the **full Pages site** exactly as the workflow assembles it (landing page +
browser game under `/play/`):

```bash
./web/build.sh                                   # -> web/build/*  (needs emcc on PATH)

rm -rf /tmp/ironwave-site && mkdir -p /tmp/ironwave-site/play
cp -r site/. /tmp/ironwave-site/
cp -r web/build/. /tmp/ironwave-site/play/
python3 -m http.server 8000 --directory /tmp/ironwave-site
# open http://localhost:8000/?repo=YOUR_GITHUB_USERNAME/ironwave
```

The browser game needs HTTP(S) (not `file://`, because it fetches `index.data` / `index.wasm`).
To test only the game, `python3 -m http.server 8080 --directory web/build` and open
`http://localhost:8080/`.

What to check:

- Locally, before any release exists, the note under the buttons shows a fallback message
  and the buttons open `https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest`.
- After the first release is published on GitHub, open
  `http://localhost:8000/?repo=YOUR_GITHUB_USERNAME/ironwave` (or the live Pages URL): the
  "Foundry terminal" card should show the release tag and date, and the two download buttons
  should say the real asset names and sizes (for example
  `IRONWAVE-windows-x86_64.zip · 12.3 MB`). Hover over them: the link should point at
  `https://github.com/.../releases/download/v1.0.0/IRONWAVE-windows-x86_64.zip`.
- **Play in browser** only appears when `play/index.html` is actually served (the assembled
  Pages folder or the live site). On `site/` alone or `file://`, it stays hidden. When it is
  visible, clicking it loads `/play/`, the game's title screen appears (allow a few seconds
  for the ~13 MB `index.data` asset bundle to download), and keyboard/mouse (desktop) or
  touch controls (phone/tablet) work.
- Click **Copy** on a command block: the button should briefly change to "Copied".
- Resize the window to phone width: the buttons stack full-width, nothing overflows
  horizontally, and the controls table is still readable.
- Open the deployed URL `https://YOUR_GITHUB_USERNAME.github.io/ironwave/` with no
  `?repo=` parameter and confirm the same live values appear (this proves the
  hostname/path detection works).

### 9.4 Custom domain (optional)

Settings → Pages → Custom domain lets you serve the page from your own domain (for example
`ironwave.example.com`) with HTTPS. The page falls back to `FALLBACK_REPO` on a custom domain
because it can no longer read `owner/repo` from the URL — edit that constant and commit. This
is entirely optional; the `github.io` URL works out of the box.

---

## 10. GitHub Actions workflows

Three workflows ship in `.github/workflows/`. You do not have to edit them to get started.

| Workflow | File | Triggers | Purpose |
|---|---|---|---|
| **Release** | `release.yml` | Push of a tag matching `v*`, or manual | Builds all packages, writes checksums, creates/updates the GitHub Release |
| **CI** | `ci.yml` | Push to `main`, pull requests, manual | Quick compile check on Linux (native) and Windows (cross-compile). Publishes nothing. Safe to delete. |
| **Deploy site** | `pages.yml` | Push to `main` touching `site/`, `web/`, `src/`, `assets/`, `Makefile` or the workflow, or manual | Builds the WebAssembly browser game with `web/build.sh` (Emscripten), assembles `site/` + `play/`, and deploys to GitHub Pages |

### 10.1 What `release.yml` does, job by job

```
prepare ──┬─► linux-native ──────────────┐
          ├─► windows ──────────────────┤
          ├─► vendor-raylib ──► flatpak ─┼─► release (contents: write)
          │                             ┘
```

| Job | Runner | What it does | Artifact / output |
|---|---|---|---|
| `prepare` | ubuntu-latest | Resolves the release tag from the pushed tag (or the `tag` input for manual runs) and fails fast with a clear message if there is none | output `tag` |
| `linux-native` | ubuntu-latest | Installs build deps, builds raylib 6.2 from source as a static library with CMake (and adds its X11/GL system libraries to `raylib.pc` so `make` links a binary that does not need `libraylib.so` on players' machines), runs `make`, packages `IRONWAVE/` with the binary, `run.sh`, `assets/`, README, LICENSE, THIRD_PARTY_NOTICES into a tarball | `IRONWAVE-linux-x86_64.tar.gz` |
| `windows` | ubuntu-latest | Installs MinGW-w64, make, CMake and Python, then runs `packaging/build_windows.sh` — the same script used locally (cross-compiles raylib 6.2 + `IRONWAVE.exe` with icon/manifest/version resource, stages `IRONWAVE/`, builds and checks the zip). If that script is ever missing, an inline fallback builds the same layout using raylib's prebuilt Windows release. The script downloads the raylib source tarball itself if `packaging/vendor/` is empty. | `IRONWAVE-windows-x86_64.zip` |
| `vendor-raylib` | ubuntu-latest | Downloads the raylib 6.2 source tarball from GitHub, verifies its SHA-256 (`RAYLIB_SOURCE_SHA256`, `df7a1312…b5ee`) and uploads it as an artifact. Needed because `packaging/vendor/` is gitignored, while the Flatpak manifest references it as a local archive (`../vendor/raylib-6.2.tar.gz`). | `raylib-vendor` artifact (5-day retention) |
| `flatpak` | ubuntu-latest inside the Flathub build container `ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11` (`--privileged`) | Places the `raylib-vendor` artifact at `packaging/vendor/`, checks that `packaging/flatpak/io.github.ironwave.IRONWAVE.yml` and the tarball exist, then uses `flatpak/flatpak-github-actions/flatpak-builder@v6` with that manifest to build the app against the `org.kde.Platform//6.11` runtime (downloaded from Flathub) and export a single-file bundle. The container provides `flatpak-builder`, `xvfb-run`, `ccache` and the Flathub remote that the action expects; its tag matches the manifest's runtime version. | `IRONWAVE-x86_64.flatpak` |
| `release` | ubuntu-latest | Downloads all `IRONWAVE-*` artifacts into `dist/`, runs `sha256sum IRONWAVE-* > SHA256SUMS.txt`, and calls `softprops/action-gh-release@v3` with `tag_name` = the resolved tag. Re-running for the same tag updates the existing release and overwrites same-named assets. | GitHub Release with 4 assets |

**Permissions.** The workflow is least-privilege: top-level `permissions: contents: read`, and
only the `release` job requests `permissions: contents: write` so it can create the release
with the automatic `GITHUB_TOKEN`. No personal tokens or repository secrets are needed.
Pinned action versions: `actions/checkout@v7`, `actions/upload-artifact@v7`,
`actions/download-artifact@v8`, `flatpak/flatpak-github-actions/flatpak-builder@v6`,
`softprops/action-gh-release@v3` (`actions/configure-pages@v6`,
`actions/upload-pages-artifact@v5`, `actions/deploy-pages@v5` for Pages). `RAYLIB_VERSION`,
`RAYLIB_SOURCE_SHA256` and `FLATPAK_MANIFEST` are workflow-level `env` values at the top of
`release.yml`.

**Manual runs (`workflow_dispatch`).** There are two ways to start it by hand:

1. **Actions → Release → Run workflow → "Use workflow from": choose `Tag v1.0.0`** (after the
   tag exists on the remote) → Run workflow. This rebuilds and republishes that tag.
2. **Actions → Release → Run workflow → "Use workflow from": `Branch: main`** and type the
   tag (for example `v1.0.0`) into the **tag** input. The workflow builds from `main` and
   creates/updates the `v1.0.0` release; if the tag does not exist yet, GitHub creates it at
   the head of `main` when the release is published.

If you run it manually from a branch with an empty `tag` input, the `prepare` job stops
immediately with the message *"No release tag"* — nothing is built and nothing is published.
That is intentional.

### 10.2 Downloading build artifacts without publishing

Every build job uploads its package as a workflow artifact before the release job runs. To
grab a build without making a release:

1. Open the repository's **Actions** tab → click the **Release** run you want.
2. Scroll to **Artifacts** at the bottom of the run summary.
3. Click an artifact name (`IRONWAVE-windows-x86_64`, `IRONWAVE-flatpak`,
   `IRONWAVE-linux-x86_64`). GitHub wraps each artifact in a zip for download — unzip the
   download and you will find the real package (`IRONWAVE-windows-x86_64.zip`,
   `IRONWAVE-x86_64.flatpak`, `IRONWAVE-linux-x86_64.tar.gz`).
4. Artifacts expire after 90 days by default (or whatever retention is set in Settings →
   Actions → General); the release assets do not expire.

You can also start a manual run from `main` with a throwaway tag input to produce artifacts,
then delete that release in the web UI if you do not want it public.

### 10.3 Skipping the Flatpak job (if Flatpak packaging is not ready)

The `vendor-raylib` + `flatpak` jobs assume `packaging/flatpak/io.github.ironwave.IRONWAVE.yml`
exists and that Flathub is reachable from the runner (the raylib source tarball is fetched
automatically). If you want to ship only Windows (and the Linux tarball) for now:

1. In `.github/workflows/release.yml`, delete the whole `vendor-raylib:` job block and the
   whole `flatpak:` job block (from `  vendor-raylib:` down to the line before `  release:`).
2. Change the release job's `needs:` line to:

   ```yaml
       needs: [prepare, linux-native, windows]
   ```

3. Nothing else needs changing: the release step downloads `IRONWAVE-*` artifacts (so it
   simply gets the ones that exist) and uploads `dist/IRONWAVE-*` + `dist/SHA256SUMS.txt`.

The landing page already handles a missing Flatpak asset: the Flatpak button falls back to
the latest release page. You can also keep the jobs and simply leave them in place once the
manifest is ready.

If you instead want to skip the Windows job, the same pattern applies (remove the `windows:`
job and drop it from `needs:`).

### 10.4 Changing release notes used by the workflow

By default the workflow sets `generate_release_notes: true`, which makes GitHub
auto-generate a "What's Changed" list from commits and pull requests. To use the curated
v1.0.0 notes file instead, edit the `Create or update GitHub Release` step:

```yaml
        with:
          tag_name: ${{ needs.prepare.outputs.tag }}
          name: IRONWAVE ${{ needs.prepare.outputs.tag }}
          body_path: .github/RELEASE_NOTES_v1.0.0.md   # instead of generate_release_notes
          draft: false
          prerelease: false
          fail_on_unmatched_files: true
          files: |
            dist/IRONWAVE-*
            dist/SHA256SUMS.txt
```

Remember that `body_path` is a single file: create
`.github/RELEASE_NOTES_v1.1.0.md` for the next release and update the path, or set
`generate_release_notes: true` again, or simply edit the release text on GitHub after
publication. You can also set `draft: true` to have the workflow prepare a draft release that
you review and publish by hand.

### 10.5 Enabling Actions and workflow permissions

On a new personal public repository, Actions are enabled and the workflow's job-level
`permissions` work out of the box. If the Release workflow fails, check:

1. **Settings → Actions → General → Actions permissions**: "Allow all actions and reusable
   workflows" (or at least allow the actions used: `actions/*`, `flatpak/flatpak-github-actions/*`,
   `softprops/action-gh-release`).
2. **Settings → Actions → General → Workflow permissions**: the workflow asks for write access
   only in the `release` job (`contents: write`), so the default "Read repository contents"
   setting is fine. If your organization/repository policy restricts `GITHUB_TOKEN`
   permissions or you see `403 Resource not accessible by integration` on the release step,
   switch this to **Read and write permissions** (and save). "Allow GitHub Actions to create
   and approve pull requests" is **not** required.
3. **Tag rulesets / branch protection** (only if you configured them): make sure they do not
   block tags matching `v*` or the default branch from receiving the workflow's release
   commit/tag. Fresh repositories have none.

### 10.6 Troubleshooting the workflows

| Symptom | Cause / fix |
|---|---|
| Pushing a commit fails with *"refusing to allow an OAuth App / GitHub App to create or update workflow `.github/workflows/release.yml` without `workflow` scope"* | Your git credential lacks the `workflow` scope. With `gh`: `gh auth refresh -h github.com -s workflow`, then push again. With a PAT: create a new token with the `workflow` scope (classic) or "Workflows: Read and write" (fine-grained). |
| Tag pushed, but no Release run appears | The tag must be pushed separately (`git push origin v1.0.0`); `git push` alone does not push tags. Check `git ls-remote --tags origin` and `git tag -l`. Confirm the tag starts with `v` (`v1.0.0`, not `1.0.0`). Also check Actions is enabled. |
| `prepare` job fails with *"No release tag"* | Manual run started from `main` without filling the `tag` input. Re-run choosing the tag under "Use workflow from", or type `v1.0.0`. |
| Release step fails with `403 Resource not accessible by integration` / `GitHub Releases requires a token` | The job needs `permissions: contents: write` (already set on `release`) and the repository must allow it — see 10.5. If the tag is protected by a ruleset, allow GitHub Actions or use a PAT via a secret. |
| Release step fails with *"files glob matched nothing"* or `fail_on_unmatched_files` | One of the build jobs did not upload its artifact, or the release job ran without `dist/` files. Check the build job logs first. If you removed a build job, make sure it is also removed from `release.needs`. |
| Linux job: `Package raylib was not found` / `pkg-config: raylib` errors, or link errors about `XConvertSelection`, `glX…` | The `sed` line that adds `-lGL -lm -lpthread -ldl -lrt -lX11` to `/usr/local/lib/pkgconfig/raylib.pc` did not run or raylib's pkg-config location changed. Check the "Build and install raylib" step log for `pkg-config --libs raylib`; it must list those libraries, not just `-lraylib`. |
| Linux job: *"build/ironwave links against libraylib.so"* | raylib was installed as a shared library. Keep `-DBUILD_SHARED_LIBS=OFF` in the CMake configure step. |
| Linux job: raylib build times out or CMake configure fails | Re-run the job (transient GitHub network issue while downloading the raylib source tarball); or vendor raylib like the Windows/Flatpak jobs do. The raylib version is pinned by `RAYLIB_VERSION: '6.2'` at the top of the workflow. |
| Windows job fails at `packaging/build_windows.sh` with `missing tool x86_64-w64-mingw32-…` | The apt package names on the runner changed. Needed: `gcc-mingw-w64-x86-64` (gcc, cpp) and `binutils-mingw-w64-x86-64` (ar, ranlib, windres, objdump), plus `make`, `cmake`, `python3`, `curl`, `ca-certificates`. |
| Windows job: `sha256sum: WARNING: 1 computed checksum did NOT match` | The vendored `packaging/vendor/raylib-6.2.tar.gz` is not the exact upstream 6.2 tarball expected by the script. Re-download it or delete it so the script fetches a fresh copy (it verifies the checksum itself). |
| Windows job: *"ERROR: IRONWAVE.exe depends on non-system MinGW DLLs"* / unexpected `lib…` imports | The link step picked up shared libraries from the runner. The script links with `-static -static-libgcc`; make sure the mingw packages are the `-posix`/`-win32` static variants from Ubuntu (default) and not a custom toolchain. |
| Windows job: *"ERROR: IRONWAVE.exe is not a GUI-subsystem binary"* | The resource/`-mwindows` flag was lost. Do not remove the `-mwindows` flag from the link command. Note that the inline fallback deliberately has no such check; prefer `packaging/build_windows.sh`. |
| Flatpak job: *"Missing Flatpak manifest"* preflight error | `packaging/flatpak/io.github.ironwave.IRONWAVE.yml` is not committed at that path. Commit the manifest files, fix `FLATPAK_MANIFEST` in `release.yml`, or remove the job (section 10.3). |
| `vendor-raylib` job fails with `sha256sum: WARNING: 1 computed checksum did NOT match` or a curl error | The raylib 6.2 source archive could not be downloaded or no longer matches `RAYLIB_SOURCE_SHA256`. Re-run the job for a transient network failure; if GitHub changed the archive (rare), update `RAYLIB_SOURCE_SHA256` in `release.yml` and the `sha256` in the Flatpak manifest to the new checksum. |
| Flatpak job: `Check Flatpak manifest and vendored raylib are present` fails with `test -s packaging/vendor/raylib-6.2.tar.gz` | The `raylib-vendor` artifact was not downloaded into `packaging/vendor/` (check the "Place vendored raylib source for the manifest" step and that the `download-artifact` step uses `name: raylib-vendor`, `path: packaging/vendor`). |
| Flatpak job: `flatpak-builder: command not found`, `xvfb-run: command not found`, or `No remote refs found for 'flathub'` | The job lost its `container:` block (or `options: --privileged`). The `flatpak/flatpak-github-actions` action expects the Flathub build container (`ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11`, `options: --privileged`), as in the action's own README, and needs `--privileged` for bubblewrap/ostree inside the container. |
| Flatpak job fails inside flatpak-builder while installing/building the runtime (`org.kde.Platform//6.11` / `org.kde.Sdk//6.11`) | The action's `--install-deps-from=flathub` downloads the runtime/SDK from Flathub inside the container. Transient Flathub/network failures: re-run the job. If the KDE runtime version moved on Flathub, update `runtime-version`/`sdk` in the manifest, the matrix in `packaging/build_flatpak.sh`, **and** the container tag in `release.yml` (`kde-6.11` ↔ `6.11`; available tags include `kde-6.10`, `kde-6.11`, `gnome-50`, …) to versions that exist. |
| Flatpak job: `Build failed: Error: Command failed: xvfb-run … flatpak-builder …` with a manifest/source error | Scroll up in the log to the first `flatpak-builder` error. Typical causes: a missing file referenced by the manifest (`../../src`, `../../assets`, `../vendor/raylib-6.2.tar.gz` not committed), or a manifest with relative paths moved away from `packaging/flatpak/`. |
| Flatpak job: `flatpak-builder` cannot find `../vendor/raylib-6.2.tar.gz` or `../../src` | The manifest uses paths relative to `packaging/flatpak/`. Checkout depth or a moved manifest can break this. Keep the manifest in `packaging/flatpak/` and the vendor tarball in `packaging/vendor/`. |
| Flatpak bundle downloads on players' machines ask for a runtime that cannot be found | Those players have no Flathub remote. `flatpak install` will normally offer to add it; otherwise run `flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo` and retry. |
| Actions fail referencing an action version (e.g. *"Unable to resolve action … v7"*, Node runtime deprecation warnings) | Action majors advance over time. Check the action's GitHub page for the current major and bump the `uses:` line. The pinned versions in this kit are known good as of December 2026. |
| `remote: error: File … exceeds GitHub's file size limit of 100.00 MB` when pushing | A large build output was committed (most likely `dist/`, `packaging/windows/.build/`, or a Flatpak build/repo directory). If the commit was never pushed: fix `.gitignore`, run `git rm -r --cached <path>`, then `git commit --amend`. If it is already pushed: remove it with `git filter-repo` (or the BFG Repo-Cleaner) and force-push, and ask collaborators to re-clone. Test with `git ls-files -z \| xargs -0 du -h \| sort -rh \| head`. |
| Warning: *"packaging/vendor/raylib-6.2.tar.gz is 50.58 MB; this exceeds GitHub's file size limit of 50.00 MB"* | You have force-added the raylib source cache (`packaging/vendor/` is in `.gitignore` on purpose). Remove it from the index again: `git rm -r --cached packaging/vendor` (and amend the commit if it was not pushed yet). |
| Landing page deploys but shows the fallback message | Either no release exists yet, or the API call failed (rate limit / ad-blocker). Open the browser console on the page; check `https://api.github.com/repos/YOUR_GITHUB_USERNAME/ironwave/releases/latest` in a browser tab. Confirm the repo is public, the latest release is published (not a draft), and the asset names match the patterns in section 9.1. |
| Pages workflow fails with *"Get Pages site failed"* / *"Not Found"* | Pages is not enabled or its source is not "GitHub Actions". Go to Settings → Pages → Build and deployment → Source → **GitHub Actions**, then re-run the workflow. Private repositories need a paid plan for Pages. |
| Pages deploys, but the server *"play/"* folder is missing or the **Play in browser** button does not appear | The web build step failed or was skipped (the workflow treats it as non-fatal and still deploys the landing page). Open the **Deploy site (GitHub Pages)** run → **Build landing page + browser game** job → **Build browser game (WebAssembly)** step; it has a yellow warning / failed step log. Fix the reported `emcc` error and re-run. The button uses a `HEAD` request for `play/index.html` — it only appears when that file is deployed (it is intentionally hidden on plain `site/` previews and `file://`). |
| Web build fails on the runner with an Emscripten incompatibility (e.g. `wasm-ld: error: … libraylib.web.a …`, unknown `-s` option, or `emcc: error`) | CI installs the latest Emscripten via `mymindstorm/setup-emsdk@v16`. The vendored `web/vendor/libraylib.web.a` and `web/build.sh` are known good with the toolchain on the dev machine; if a newer SDK breaks the link, pin a matching version under `with: version:` in `.github/workflows/pages.yml` (for example `version: '4.0.0'`). |
| Web build succeeds but the game does not start in the browser | Remember the game must be served over HTTP(S) (GitHub Pages does this); `index.data` (~13 MB) and `index.wasm` must be deployed next to `index.html`. Check the browser devtools Network/Console tabs; hard-refresh to bypass a cached old build. |
| Pages workflow has no permission to deploy (`pages: write` / `id-token: write`) | Ensure the repository/org policy allows the workflow's `pages` and `id-token` permissions; the workflow file already requests them at the top level. Also confirm the `github-pages` environment exists (it is created automatically on first deploy) and has no required reviewers blocking it. |

---

## 11. Common first-push problems (git and GitHub)

| Problem | Fix |
|---|---|
| `fatal: Author identity unknown` on `git commit` | Set `git config --global user.name "Your Name"` and `git config --global user.email "you@example.com"` (section 3.2), then commit again. |
| `error: remote origin already exists` | `git remote set-url origin https://github.com/YOUR_GITHUB_USERNAME/ironwave.git` (or `git remote remove origin` and add it again). |
| `gh repo create` says the repository name already exists | You already have a repo with that name. Either use another name (`ironwave-game`) and update URLs, or connect the existing repo: create it empty on GitHub (no README), then `git remote add origin …` + `git push -u origin main`. |
| `Updates were rejected because the remote contains work that you do not have locally` | The GitHub repo was initialized with a README/license when created. Either delete the repo and recreate it empty, or pull first: `git pull --rebase origin main` (resolve conflicts if any) and push again. |
| `Support for password authentication was removed` when pushing over HTTPS | Use a Personal Access Token as the password (section 5, Step 3), or `gh auth setup-git` if `gh` is installed. |
| `Permission denied (publickey)` with SSH | Your SSH key is not added to GitHub or not loaded: `ssh -T git@github.com` for details; add `~/.ssh/id_ed25519.pub` under GitHub → Settings → SSH and GPG keys. |
| `src refspec main does not match any` | No commit exists yet (`git add . && git commit -m "IRONWAVE v1.0.0"`), or your branch is `master`: rename with `git branch -M main`. |
| Accidentally committed `dist/` or `build/` | `git rm -r --cached dist build packaging/windows/.build packaging/flatpak/.repo`, fix `.gitignore`, then `git commit --amend --no-edit` (if not pushed) or a new commit (if pushed). |
| Want to push an existing local repo after creating it via the web UI | `git remote add origin <url>` then `git push -u origin main`. |

---

## 12. Optional extras

### 12.1 Social preview image

**Settings → General → Social preview → Edit → Upload an image.** GitHub recommends
1280×640 px (PNG/JPG, under 1 MB). Good candidates already in the repository:

- `docs/logo_preview.png` or `docs/logo_mockup.png` (logo design previews), or
- `assets/logo.png` (384×104; GitHub will letterbox it on a dark card), or
- a 1280×640 composition you make from `assets/icon.png` + `assets/logo.png` on the
  `#16141f` background used by the landing page.

The same preview appears when the repository or landing page is shared on social media.

### 12.2 README badges and download links (for the lead to merge into `README.md`)

Badges (GitHub-native workflow badges + shields.io static badges):

```markdown
[![Release](https://github.com/YOUR_GITHUB_USERNAME/ironwave/actions/workflows/release.yml/badge.svg)](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest)
[![CI](https://github.com/YOUR_GITHUB_USERNAME/ironwave/actions/workflows/ci.yml/badge.svg)](https://github.com/YOUR_GITHUB_USERNAME/ironwave/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-ffbc4a.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20(Flatpak)-4ee6d3.svg)
![raylib](https://img.shields.io/badge/raylib-6.2-ffbc4a.svg)
```

A drop-in "Download & play" section for the README:

```markdown
## Download & play

**[Download the latest release](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest)**

| Platform | Direct download | Install |
|---|---|---|
| Windows 10/11 (64-bit) | [IRONWAVE-windows-x86_64.zip](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-windows-x86_64.zip) | Unzip, keep `assets/` beside `IRONWAVE.exe`, run it |
| Linux (Flatpak) | [IRONWAVE-x86_64.flatpak](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-x86_64.flatpak) | `flatpak install --user ./IRONWAVE-x86_64.flatpak` then `flatpak run io.github.ironwave.IRONWAVE` |
| Linux (tarball, advanced) | [IRONWAVE-linux-x86_64.tar.gz](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/IRONWAVE-linux-x86_64.tar.gz) | Extract, then `cd IRONWAVE && ./run.sh` |
| Checksums | [SHA256SUMS.txt](https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest/download/SHA256SUMS.txt) | `sha256sum -c SHA256SUMS.txt` |
| Landing page | [YOUR_GITHUB_USERNAME.github.io/ironwave](https://YOUR_GITHUB_USERNAME.github.io/ironwave/) | Automatic download buttons for the latest release |

Or build from source: `make && ./run.sh` (needs raylib 6.x and a C11 compiler).
```

Replace `YOUR_GITHUB_USERNAME` with `abdul-rafay-mirza` (or your username). The
`releases/latest/download/<asset>` links become valid as soon as the first release is
published with those asset names.

### 12.3 Browser build (WebAssembly) on GitHub Pages

The repository includes a browser port in `web/`:

| File | Purpose |
|---|---|
| `web/build.sh` | Builds the WebAssembly version with Emscripten (`emcc`): compiles `src/main.c` against `web/vendor/libraylib.web.a`, preloads `assets/` into the virtual filesystem, and writes `index.html`, `index.js`, `index.wasm`, `index.data` (+ `logo.png`) into `web/build/` |
| `web/shell.html` | Page shell around the canvas: loading screen, keyboard/mouse handling, and touch controls (virtual joystick + dash/pickup/swap/pause buttons) for phones and tablets |
| `web/vendor/` | Prebuilt raylib 6.2 web library and headers (`libraylib.web.a`, `raylib.h`, `raymath.h`) |

How it is published:

- `.github/workflows/pages.yml` runs `./web/build.sh` on every Pages deployment (Ubuntu
  runner, Emscripten installed with `mymindstorm/setup-emsdk@v16`, `version: latest`), then
  copies `site/` → `_site/` and `web/build/` → `_site/play/`, and deploys `_site/` to Pages.
- The landing page (`site/index.html`) probes `play/index.html` with a `HEAD` request and
  reveals the **Play in browser — no download** button (and the "Play online" nav link) only
  when the browser build is actually deployed. The link target is `play/`, so the game lives
  at `https://YOUR_GITHUB_USERNAME.github.io/ironwave/play/`.
- The browser build is **not** attached to GitHub Releases and is **not** built by
  `release.yml`; it ships only through Pages. Local play: `./web/build.sh` then
  `python3 -m http.server 8080 --directory web/build` and open `http://localhost:8080/`
  (it must be served over HTTP, not `file://`).

Caveats and tips:

- The first load downloads about 13 MB (`index.data` holds the sprites, music and sound
  effects), so give it a few seconds on slow connections; it is cached by the browser
  afterwards.
- Browsers block audio until the player interacts with the page; the shell asks for a click/
  tap on the canvas, after which sound plays normally. Pressing `M` still mutes/unmutes.
- On phones/tablets the shell switches to touch controls with auto-aim once a touch is
  detected; desktop uses the same keyboard + mouse controls as the native game.
- If you change `src/`, `assets/` or `web/shell.html`, the Pages workflow redeploys
  automatically (its `paths:` filter includes `src/**`, `assets/**` and `web/**`).
- If the Emscripten build ever fails on the runner (new SDK incompatibility), pin a known-good
  version under `with: version:` in `pages.yml`; until it succeeds, the landing page still
  deploys without the Play button.
- To ship the web build only, delete the `web` steps from `pages.yml`; the landing page then
  deploys alone and the Play button stays hidden.

---

## 13. Licensing and third-party notices

- **`LICENSE`** (project root) — MIT License, copyright `2026 IRONWAVE contributors`. It
  covers the IRONWAVE source code, asset generators, packaging scripts, documentation, and all
  AI-generated assets (sprites, audio, font, icon, logos), which were created for this
  project. GitHub detects it automatically and displays "MIT license" on the repository.
- **`THIRD_PARTY_NOTICES.md`** — explains that binaries include/link against **raylib 6.2**
  (zlib/libpng license, Copyright © 2013–2026 Ramon Santamaria (@raysan5)), that raylib embeds
  other permissively licensed libraries (GLFW, miniaudio, stb, cgltf, dr_wav/mp3/flac, etc.)
  whose license texts live in raylib's `src/external` directory, and that the Flatpak bundle
  relies on the Freedesktop/KDE runtimes downloaded by Flatpak from Flathub.
- Both MIT and raylib's zlib license are permissive and compatible; nothing in the packaging
  scripts adds extra restrictions. You do not need to register or pay anything to publish.
- The Windows zip already includes `LICENSE.txt` and `README.txt` (with a raylib credit);
  the Flatpak installs `LICENSE` into `/app/share/licenses/ironwave/LICENSE`.

---

## 14. Post-publish verification checklist

After the first release and Pages deployment, walk through this list:

**Repository**

- [ ] `https://github.com/YOUR_GITHUB_USERNAME/ironwave` loads with `README.md` rendered.
- [ ] The sidebar shows the description, website (Pages URL), topics, "MIT license", and
      Releases.
- [ ] The Issues tab is enabled and shows the Bug report / Feature idea templates.
- [ ] `git ls-files | grep -E '^(dist|build|screenshots)/'` prints nothing, and
      `packaging/windows/.build` is not tracked.
- [ ] The biggest tracked files are the music WAVs in `assets/audio/` (~4.7 MB); nothing
      from `dist/`, `build/`, `web/build/`, `packaging/vendor/` or packaging scratch folders
      is tracked.

**Release (`https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest`)**

- [ ] Title and notes are readable and mention the install steps.
- [ ] Exactly the intended assets are attached: `IRONWAVE-windows-x86_64.zip`,
      `IRONWAVE-x86_64.flatpak`, `IRONWAVE-linux-x86_64.tar.gz`, `SHA256SUMS.txt`.
- [ ] The tag is `v1.0.0`, and the release is marked "Latest" (not draft/pre-release).
- [ ] Downloading each asset works; `sha256sum -c SHA256SUMS.txt` reports `OK` for every file
      it lists.
- [ ] **Windows:** unzip to a fresh folder, confirm `IRONWAVE/IRONWAVE.exe` and
      `IRONWAVE/assets/` are siblings, launch the game, reach the title screen, start a run,
      confirm audio (press `M` if needed).
- [ ] **Linux:** `flatpak install --user ./IRONWAVE-x86_64.flatpak`, launch from the
      application menu and via `flatpak run io.github.ironwave.IRONWAVE`, reach the title
      screen, start a run, confirm audio.
- [ ] **From source:** `git clone … && make && ./run.sh` works on a machine with raylib 6.x.

**Landing page (`https://YOUR_GITHUB_USERNAME.github.io/ironwave/`)**

- [ ] Settings → Pages shows Source = GitHub Actions and the latest deployment succeeded.
- [ ] The page loads over HTTPS with the icon, styles, and no console errors.
- [ ] The "Foundry terminal" card shows `v1.0.0` and the publish date.
- [ ] "Download for Windows" links to `…/releases/download/v1.0.0/IRONWAVE-windows-x86_64.zip`
      and the Flatpak button to `…/IRONWAVE-x86_64.flatpak` (hover or inspect the link).
- [ ] The install commands show the real asset names and the Copy buttons work.
- [ ] On a phone-width viewport, buttons stack, text wraps, and the controls table scrolls
      or fits without horizontal page overflow.
- [ ] Opening the page from a local file (no `?repo=`) still works via `FALLBACK_REPO` and
      falls back gracefully if there is no network.

**Browser build (`https://YOUR_GITHUB_USERNAME.github.io/ironwave/play/`)**

- [ ] The **Deploy site (GitHub Pages)** workflow run is green in both jobs
      (`Build landing page + browser game` and `Deploy to GitHub Pages`).
- [ ] The landing page shows the **Play in browser — no download** button (and the "Play
      online" nav link) on the live site; it is hidden when previewing `site/` alone.
- [ ] Clicking **Play in browser** opens `/play/`, the loading bar completes, and the
      IRONWAVE title screen appears.
- [ ] Starts a run with keyboard + mouse on desktop; on a phone/tablet, touch controls
      (joystick, dash, pickup, swap, pause) respond once the screen is tapped.
- [ ] Audio starts after the first click/tap, and `M` mutes/unmutes.

**CI and future releases**

- [ ] Pushing a commit to `main` runs the **CI** workflow and both jobs are green.
- [ ] For the next version: bump nothing in the workflow except the tag — commit your changes,
      `git tag -a v1.0.1 -m "IRONWAVE v1.0.1" && git push origin v1.0.1`, and confirm the new
      release appears with fresh assets and updated `SHA256SUMS.txt`. The landing page and
      `/releases/latest/download/…` links pick up the new version automatically.

---

## 15. Quick reference

```text
Repository        https://github.com/YOUR_GITHUB_USERNAME/ironwave
Latest release    https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases/latest
All releases      https://github.com/YOUR_GITHUB_USERNAME/ironwave/releases
Landing page      https://YOUR_GITHUB_USERNAME.github.io/ironwave/
Issues            https://github.com/YOUR_GITHUB_USERNAME/ironwave/issues
Actions           https://github.com/YOUR_GITHUB_USERNAME/ironwave/actions

Direct latest downloads (valid once a release with these asset names exists):
  …/releases/latest/download/IRONWAVE-windows-x86_64.zip
  …/releases/latest/download/IRONWAVE-x86_64.flatpak
  …/releases/latest/download/IRONWAVE-linux-x86_64.tar.gz
  …/releases/latest/download/SHA256SUMS.txt
```

| Task | Command |
|---|---|
| Create repo + first push (gh) | `git init -b main && git add . && git commit -m "IRONWAVE v1.0.0" && gh repo create ironwave --public --source=. --remote=origin --push` |
| Tag a release (triggers workflow) | `git tag -a v1.0.0 -m "IRONWAVE v1.0.0" && git push origin v1.0.0` |
| Re-run release workflow for a tag | Actions → Release → Run workflow → "Use workflow from": Tag `v1.0.0` |
| Manual release with local packages | `gh release create v1.0.0 dist/IRONWAVE-windows-x86_64.zip dist/IRONWAVE-x86_64.flatpak dist/SHA256SUMS.txt --title "IRONWAVE v1.0.0" --notes-file .github/RELEASE_NOTES_v1.0.0.md` |
| Read workflow run logs | `gh run list --workflow=release.yml` then `gh run view <run-id> --log` |
| Watch a release run | `gh run watch` |
| List release assets | `gh release view v1.0.0` |
| Local preview of landing page | `python3 -m http.server 8000 --directory site` → `http://localhost:8000/` |
| Build packages locally | `packaging/build_windows.sh` and `packaging/build_flatpak.sh` → `dist/` |

Related files in this kit:

| File | Purpose |
|---|---|
| `LICENSE`, `THIRD_PARTY_NOTICES.md` | MIT license + third-party license notes |
| `.github/workflows/release.yml` | Tag-triggered release build and publish |
| `.github/workflows/ci.yml` | Build check on pushes and pull requests |
| `.github/workflows/pages.yml` | Deploys `site/` to GitHub Pages |
| `.github/RELEASE_NOTES_v1.0.0.md` | Ready-to-use release notes for v1.0.0 |
| `.github/ISSUE_TEMPLATE/`, `.github/pull_request_template.md` | Issue forms and PR checklist |
| `site/` | Static landing page (see `site/README.md`) |
| `.gitattributes` | Line-ending normalization and binary markers |
