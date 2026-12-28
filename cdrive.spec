Name:           cdrive
Version:        1.4.0
Release:        1%{?dist}
Summary:        Professional command-line interface for Google Drive

License:        MIT
URL:            https://github.com/batuhantrkgl/CDrive
Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  pkgconfig
BuildRequires:  pkgconfig(libcurl)
BuildRequires:  pkgconfig(json-c)

%description
cdrive is a professional, lightweight command-line interface for Google Drive.
Features include OAuth2 authentication, interactive folder browsing, resumable
downloads, multi-file uploads, search, and structured JSON output.

%prep
%autosetup -n CDrive-%{version}

%build
%set_build_flags
%make_build

%install
%make_install PREFIX=%{_prefix} BINDIR=%{_bindir} MANDIR=%{_mandir}

%check
%{buildroot}%{_bindir}/%{name} help >/dev/null

%files
%license LICENSE
%doc README.md
%{_bindir}/%{name}
%{_mandir}/man1/%{name}.1*

%changelog
* Mon Dec 28 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.4.0-1
- Add pure C99 client-side E2E encryption: ChaCha20-Poly1305 AEAD + PBKDF2-HMAC-SHA256 (CDRVENC1 envelope)
- Add cdrive upload --encrypt (-e) and cdrive pull --decrypt (-d) with CDRIVE_PASSPHRASE support

* Mon Dec 28 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.3.0-1
- Reorganize sources cleanly under src/ and man/cdrive.1
- Add pure-C MD5 (src/md5.c), config module (src/config.c), drives, revisions, star/unstar, verify, shortcut
- Add .cdriveignore / --exclude, MD5 sync verification, --watch polling, sync summary, and resumable ETA
- Upgrade interactive pull TUI with sizes, dates, / filter, and o/i/r/d hotkeys
- Add Dockerfile, Winget manifest, APT repo builder script, and exclude debuginfo RPMs

* Mon Dec 28 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.2.0-1
- Add open, du, and list --sort/--reverse/--limit
- Add one-line installers (install.sh, install.ps1) and Homebrew/Scoop/AUR manifests
- Add man page (cdrive.1), SECURITY.md, CONTRIBUTING.md, issue templates, and automated test suite

* Mon Dec 28 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.1.0-1
- Add file lifecycle commands: info/stat, mv, cp, rm (trash/--permanent), restore, empty-trash
- Add permissions management (list/revoke) and share --anyone public links
- Add about/quota, list -l, tree, cat, search filters, Shared Drives, and path:/... addressing
- Add resumable chunked uploads (>=5 MB), Google Workspace export (--format), recursive upload/pull, and one-way sync
- Add --no-color, --quiet/-q, --profile, --port, env-var token auth, and bash/zsh/fish completions

* Mon Dec 28 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.0.4-1
- Enable native TLS (Schannel/SecureTransport) for Windows and macOS CI builds
- Fix self-updater for raw release binaries, armhf matching, and SHA-256 verification
- Add OAuth2 PKCE (S256), state CSRF validation, and strict request-line parsing
- Fix JSON output escaping/error handling, pagination, HTTP 416 resume safety, and globbing
- Remove shell system() calls and redundant pre-upload API round trips

* Sat Sep 12 2026 Batuhan Türkoğlu <batuhanturkoglu37@gmail.com> - 1.0.3-1
- Initial release of cdrive 1.0.3 for Fedora COPR
