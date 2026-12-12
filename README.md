# Seventh Umbral

This is a fork of [jpd002/SeventhUmbral](https://github.com/jpd002/SeventhUmbral), a server emulator and launcher for Final Fantasy XIV 1.x. The fork works on the launcher:

- Log in and account creation for [BahamutXIV](https://github.com/BahamutXIV/bahamut) servers, inside the launcher window.
- The hosted and a local Bahamut server in the server list.
- A 32-bit Windows release built for Windows XP SP3 and later, published by GitHub Actions.

No game files are included. You need your own copy of the game.

## Status

The release is built for 32-bit x86 Windows XP SP3 and later. The build checks the executable headers and DLL imports against XP. The interface and installer have been exercised under Wine only.

**It has not been run on Windows XP or on any other version of Windows, and it has not launched the real game client.**

## Get the launcher

Download one of these from the Releases page of this repository:

| File | Use |
|---|---|
| `sumlauncher-<version>.exe` | Installer. Needs administrator rights. |
| `SeventhUmbralLauncher-<version>-xp-x86.zip` | Portable. Extract and run `Launcher.exe` from the extracted folder. |
| `SHA256SUMS.txt` | Checksums of the two files above. |

No runtime or redistributable has to be installed. The files are not code signed, so Windows may warn before running them.

The launcher reads `servers.xml` from the folder that holds `Launcher.exe`.

### Upgrading

The installer keeps an existing `servers.xml`, including your edits, if it contains the address of the hosted Bahamut API. Otherwise it renames the file to `servers.xml.bak` (then `servers.xml.bak2`, and so on), installs the new list and tells you. Copy your own entries back from the backup. Uninstalling removes `servers.xml` and leaves the backups.

Extracting a newer zip over an old folder overwrites `servers.xml`, so copy it first if you edited it.

## Game client

You need Final Fantasy XIV 1.23b, client version `2012.09.19.0001`.

On first start the launcher offers the installation it finds in the registry, or asks for a folder. Choose the folder that contains `ffxivboot.exe`. **Game Settings...** changes it later.

If the client is older than 1.23b, the launcher offers to patch it. The built-in patcher downloads from `ffxivpatches.s3.amazonaws.com`, which refused requests when this was written, so bring a client that is already at 1.23b. If you have the patch files, the patcher skips every file that is already in the download folder (by default `ffxiv_patches` in My Documents, keeping the `<id>\patch\` layout) with the right size and checksum.

## Servers

Pick a server in the **Server** box at the bottom of the window.

| Entry | Login | Address |
|---|---|---|
| Bahamut (default) | In the launcher | `bahamut.stegall.me` |
| Bahamut Local | In the launcher | `127.0.0.1` |
| Van Darnus Server | The server's web page | `vandarnus.seventhumbral.org` |

You can also type an address. A typed address gets a page with a **Launch!** button and no login, which suits the legacy server only.

### Accounts and login

For a Bahamut server, enter a username and password and press **Log In**. The game starts when the login succeeds.

To register, press **Create Account**, enter the password twice and press **Create Account** again. The launcher then logs in. Usernames are 3 to 32 characters from `A-Z`, `a-z`, `0-9`, `_` and `-`. Passwords are 8 to 128 bytes. The server has the final say, limits how often you may try, and may have registration turned off.

The launcher remembers the last username. It does not save the password.

### Local Bahamut server

The `Bahamut Local` entry expects a server on the same computer, with the API at `http://127.0.0.1:8080/api/v1` and the lobby on port `54994`. To run one, follow `docs/getting-started.md` in [BahamutXIV/bahamut](https://github.com/BahamutXIV/bahamut), on Windows x64 or with Docker. That repository was private when this was written, so you need access to it. It does not run on Windows XP. Register from the launcher or with the server's `dbtool.py create-account`.

The launcher accepts plain `http` only for `127.0.0.1`, `localhost` and `::1`. A server on another computer needs its API behind `https`.

### servers.xml

```xml
<Servers>
	<Server Name="Bahamut" Address="bahamut.stegall.me" ApiUrl="https://bahamut.stegall.me:443/api/v1" Default="true" />
	<Server Name="My Server" Address="192.168.1.10" ApiUrl="https://myserver.example/api/v1" />
	<Server Name="Legacy" Address="example.org" LoginUrl="https://example.org/login.php" />
</Servers>
```

| Attribute | Required | Meaning |
|---|---|---|
| `Name` | Yes | Name shown in the list. |
| `Address` | Yes | Lobby host name or IPv4 address given to the game. |
| `ApiUrl` | No | Bahamut auth API. Login happens in the launcher. |
| `LoginUrl` | No | Web login page, used when there is no `ApiUrl`. |
| `Default` | No | `true` selects this server until you have used another. |

The game is given the IPv4 address that `Address` resolves to.

## TLS

For `ApiUrl` servers the launcher uses its own TLS 1.2 client (mbedTLS), because Windows XP's TLS support is too old for the hosted server. It verifies the certificate chain and the host name, and it does not follow redirects.

It trusts ISRG Root X1 and X2 (Let's Encrypt), not the Windows certificate store. For a server with a different certificate authority, put the CA certificate in PEM form in `cacert.pem` next to `Launcher.exe`. It is added to the built-in roots. The certificate has to name a DNS host: `https` to a bare IP address is rejected.

The built-in roots match the hosted server's certificate chain only as long as that chain leads to ISRG Root X1 or X2. If the server's chain changes, `cacert.pem` is the workaround.

The web login page of a `LoginUrl` server is displayed by Internet Explorer's control and is limited to what that supports.

## Windows XP notes

- Service Pack 3, 32-bit.
- A Pentium Pro, Pentium II or later class processor (i686). The build does not require SSE.
- Set the date, time and time zone correctly. A wrong clock makes the login fail with a certificate date error.

## Building

Only Docker and a Unix shell are needed:

```sh
bash tools/build-release.sh
```

The script builds `docker/Dockerfile` (i686 mingw-w64), checks the result for XP compatibility and writes:

```
build/xp/Launcher.exe
dist/SeventhUmbralLauncher/
dist/SeventhUmbralLauncher-<version>-xp-x86.zip
dist/sumlauncher-<version>.exe
dist/SHA256SUMS.txt
```

The version is `APP_VERSIONSTR` in `launcher/AppDef.h`. `dist/` is deleted and recreated on each run. `SU_BUILD_DIR` changes the build tree (default `build/xp`) and `SU_IMAGE` the image tag.

The first build downloads Debian packages, Play! Framework, Boost, zlib, mbedTLS and mingw-w64. Source archives are pinned by SHA-256. Debian package versions are not pinned.

The build has been run with Docker on an arm64 Mac, both natively and with an emulated amd64 image. Other hosts are untested.

The launcher is no longer built with Visual Studio. The other projects under `build_win32`, such as the server and editors, are still Visual Studio projects and are not built by this script.

## Testing

```sh
bash tests/run_api_tests.sh                  # API client: unit, mock HTTP and TLS tests
bash tests/run_api_tests.sh e2e <apiUrl>     # against a freshly started Bahamut auth server
bash tests/run_api_tests.sh get <url>        # one GET through the client transport
```

The tests run in a Linux container. To reach a server running in another container on `127.0.0.1`, set `DOCKER_ARGS="--network container:<name>"`.

`e2e` creates accounts and triggers rate limits, so use a server you can throw away.

The XP check runs as part of the build, along with its own tests. It can also be run on its own:

```sh
python3 tools/check_xp_compat.py <file.exe>
python3 tools/check_xp_compat.py --list <file.exe>
```

A new DLL import has to be added to `tools/xp_imports_allowlist.txt`, with a reason, or the build fails.

## Releases

`.github/workflows/release.yml` runs the API tests and the build script.

- A push to `develop`, which includes every merge, publishes a release tagged `v<version>-build.<run number>` at that commit.
- A pull request into `develop` only builds. The files are attached to the workflow run.
- A manual run publishes only when started on `develop`.

Set this up once in the fork on GitHub:

1. Enable Actions on the **Actions** tab. GitHub does not run workflows in a fork until then.
2. Make `develop` the default branch (**Settings > General**). The alternative is to keep `.github/workflows` on the default branch identical to `develop`. GitHub does not let the workflow's own token create a release for a commit whose workflow files differ from the default branch, so publishing fails otherwise. Manual runs also need the workflow on the default branch.

No secrets are needed. Only the publishing job has write access.

If publishing fails, fix the cause and use **Re-run failed jobs**. A re-run reuses the same tag and does not replace a release that is already complete.

Change `APP_VERSIONSTR` and `APP_VERSION` in `launcher/AppDef.h`, and `launcher/changelog.html`, when the version should change. Builds are not byte-for-byte reproducible.

## Legacy server

[InstallingServer.md](InstallingServer.md) describes the original Seventh Umbral server with its PHP login pages. It is not needed for Bahamut.

## License

See [License.txt](License.txt). Releases carry the notices of the libraries linked into the launcher in `licenses/`.
