# IRONWAVE landing page (`site/`)

A single-page static download/landing site for IRONWAVE. No build step, no frameworks, no
external CDN or font requests — just `index.html`, `style.css`, `icon.png` (copied from
`assets/icon.png`) and this README.

## Preview locally

Open `site/index.html` directly in a browser, or serve it:

```bash
python3 -m http.server 8000 --directory site
# then open http://localhost:8000/?repo=abdul-rafay-mirza/ironwave
```

While previewing from `file://` or `localhost`, the page cannot guess your repository, so it
uses the `FALLBACK_REPO` constant near the top of the inline `<script>` in `index.html`
(`abdul-rafay-mirza/ironwave` by default). Either edit that constant, or append
`?repo=owner/repo` to the URL to test against a real repository.

## How the download buttons work

On GitHub Pages (`https://<owner>.github.io/<repo>/`) the page derives `owner/repo` from the
address bar and asks the GitHub API for the latest release:

```
GET https://api.github.com/repos/<owner>/<repo>/releases/latest
```

It then wires the buttons to the matching release assets by filename:

| Button / link | Matches asset name | Fallback if missing or API fails |
|---|---|---|
| Download for Windows | `windows*.zip` (e.g. `IRONWAVE-windows-x86_64.zip`) | `/releases/latest` page |
| Download for Linux (Flatpak) | `*.flatpak` (e.g. `IRONWAVE-x86_64.flatpak`) | `/releases/latest` page |
| Linux tarball (advanced) | `linux*.tar.gz` (e.g. `IRONWAVE-linux-x86_64.tar.gz`) | `/releases/latest` page |
| SHA-256 checksums | `SHA256SUMS.txt` | `/releases/latest` page |

The install commands and checksum snippets on the page also update to the real asset
filenames. The page is fully static: unauthenticated GitHub API calls are limited to 60/hour
per IP. If the limit is hit (or there is no release yet), the page degrades gracefully to
plain links to the latest release page instead of showing broken buttons.

## Deployment

The workflow `.github/workflows/pages.yml` deploys this folder to GitHub Pages. One-time setup:

1. Repository **Settings → Pages → Build and deployment → Source: GitHub Actions**.
2. Push to `main` (touching `site/`) or run the workflow manually.

See [`docs/PUBLISHING.md`](../docs/PUBLISHING.md) → "GitHub Pages bonus" for the full walkthrough
and troubleshooting.

> Note: GitHub's "Deploy from a branch" mode only lets you pick the repository root (`/`) or
> `/docs`, not `/site`. That is why the page is deployed with the Pages Actions workflow
> instead of a branch folder setting.

## Editing

- `index.html` — content, controls table, install instructions, and the repo-detection /
  download-button script at the bottom.
- `style.css` — the dark foundry palette, pixel-style buttons and responsive rules.
- `icon.png` — copy of `assets/icon.png`; replace it if the icon changes
  (`cp assets/icon.png site/icon.png`).

If you rename the repository, the deployed page keeps working automatically: it re-detects
`owner/repo` from the Pages URL on every load. The only thing to update is `FALLBACK_REPO`,
which is used solely for local previews and non-GitHub-Pages hosting.
