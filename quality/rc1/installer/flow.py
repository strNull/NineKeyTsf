"""Exercise the NSIS section branches with synthetic files and a private INI.
Run from a checkout with NSIS 3.11 and Git tags, on a local drive:
    python -X utf8 quality/rc1/installer/flow.py NEW_DIRECTORY
Only synthetic, non-elevated fixtures run. Never launch a product installer.
"""
import argparse
import configparser
import os
from pathlib import Path
import re
import shutil
import subprocess
import uuid

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
NSIS = REPO / "deps/installer-tools/nsis-3.11/makensis.exe"
SCRIPT = "installer/NineKeyTsf.nsi"


def git(*args):
    return subprocess.check_output(["git", "-C", REPO, *args]).decode("utf-8-sig")


def section(text, mode, licenses, files):
    """Only copy recognized control instructions and constrained output paths."""
    output = []
    for line in map(str.strip, text.splitlines()):
        if not line or line.startswith((";", "DetailPrint ", "MessageBox ")):
            continue
        if re.fullmatch(r'(?:ClearErrors|SetErrors|Return|Abort|Quit|RegisterTip:|Goto RegisterTip|IntOp \$3 \$3 \+ 1|'
                        r'SetCompress (?:auto|off)|SetErrorLevel [0-9$]+|StrCpy \$\d -?\d+)', line):
            output.append(line)
        elif re.fullmatch(r'\$\{(?:If|IfNot|OrIf|AndIf|EndIf|Else)}[a-zA-Z0-9$\\ _."{}!=\-]*', line):
            output.append(line)
        elif match := re.fullmatch(r'SetOutPath "\$INSTDIR(?:\\\$\{RUNTIME}([a-zA-Z_\\]*))?"', line):
            directory = (match[1] or '').strip("\\")
            output.append(line)
        elif match := re.fullmatch(r'File "([a-zA-Z0-9_*\\.\-]+)"', line):
            names = licenses if match[1] == r"..\LICENSES\*.txt" else [Path(match[1]).name]
            for name in names:
                if not re.fullmatch(r'[a-zA-Z0-9_-][a-zA-Z0-9._-]*', name):
                    raise ValueError(name)
                files.add(Path(directory) / name)
                output.append(f'File /oname={name} placeholder.txt')
        elif line == r'WriteUninstaller "$INSTDIR\Uninstall.exe"':
            output.append('File /oname=Uninstall.exe placeholder.txt')
        elif line == r'WriteUninstaller "$INSTDIR\${RUNTIME}\Uninstall.exe"':
            files.add(Path("Uninstall.exe"))
            output.extend([r'SetOutPath "$INSTDIR\${RUNTIME}"', 'File /oname=Uninstall.exe placeholder.txt',
                           'SetOutPath "$INSTDIR"'])
        elif line == r'Delete "$INSTDIR\${RUNTIME}\Uninstall.exe"':
            output.append(r'Rename "$INSTDIR\${RUNTIME}\Uninstall.exe" "$EXEDIR\failed-${RUNTIME}.exe"')
        elif line == r'RMDir /r /REBOOTOK "$INSTDIR\${RUNTIME}"':
            # Quarantine instead of deleting files or scheduling reboot work.
            output.append(r'Rename "$INSTDIR\${RUNTIME}" "$EXEDIR\removed-${RUNTIME}"')
        elif line == r'Delete /REBOOTOK "$INSTDIR\Uninstall.exe"':
            output.append(r'Rename "$INSTDIR\Uninstall.exe" "$EXEDIR\removed-${RUNTIME}.exe"')
        elif line == r'RMDir /REBOOTOK "$INSTDIR"':
            output.append('RMDir "$INSTDIR"')
        elif match := re.fullmatch(r'ReadRegStr (\$\d) HKLM "\$\{(APP|TIP)_KEY}" "(\w*)"', line):
            output.append(f'ReadINIStr {match[1]} "${{STATE}}" "{match[2]}" "{match[3] or "path"}"')
        elif match := re.fullmatch(r'WriteReg(?:Str|DWORD) HKLM "\$\{APP_KEY}" "(\w+)" (.+)', line):
            statement = f'WriteINIStr "${{STATE}}" "APP" "{match[1]}" {match[2]}'
            faults = {"NoRepair": "metadata", "InstallGeneration": "generation"}
            if match[1] in faults:
                fault = faults[match[1]]
                output.extend([f'${{If}} $Fault == "{fault}"', 'SetErrors', '${Else}', statement, '${EndIf}'])
            else:
                output.append(statement)
        elif line == r'DeleteRegKey HKLM "${APP_KEY}"':
            output.extend(['${If} $Fault == "delete"', 'SetErrors', '${Else}',
                           'DeleteINISec "${STATE}" "APP"', '${EndIf}'])
        elif match := re.fullmatch(r"""ExecWait '"\$INSTDIR\\\$\{RUNTIME}\\TipSetupActions.exe" /(\w+)'(?: (\$\d))?""", line):
            output.append(f'!insertmacro Action {match[1]}')
            if match[2]:
                output.append(f'StrCpy {match[2]} $Result')
        elif line in (r'ExecShellWait "runas" "$EXEPATH" "/MACHINE /S" SW_SHOWNORMAL',
                      r'ExecShellWait "runas" "$INSTDIR\${RUNTIME}\Uninstall.exe" "/MACHINE /S _?=$INSTDIR" SW_SHOWNORMAL',
                      r'ExecShellWait "runas" "$INSTDIR\Uninstall.exe" "/MACHINE /S _?=$INSTDIR" SW_SHOWNORMAL'):
            output.append('!insertmacro MachineCall ' + mode)
        else:
            raise ValueError(f"Review changes to the production flow before running: {line}")
    return "\n".join(output)


def build(work, nonce, ref=None):
    script = git("show", ref + ":" + SCRIPT) if ref else (REPO / SCRIPT).read_text(encoding="utf-8-sig")
    licenses = [Path(name).name for name in git("ls-tree", "-r", "--name-only", ref or "HEAD",
                                                "--", "LICENSES").splitlines() if name.endswith(".txt")]
    version = re.search(r'!define APP_VERSION "(\d+\.\d+\.\d+-[a-z]+\.\d+)"', script)[1]
    install, remove = re.findall(r'^Section "[^"]+"\n(.*?)^SectionEnd', script, re.M | re.S)
    template = (HERE / "fixture.nsi.in").read_text(encoding="utf8")
    files = set()
    for name, body in (("install", install), ("remove", remove)):
        template = template.replace(f"@{name.upper()}@", section(body, name, licenses, files))
    directory = work / version
    directory.mkdir()
    (directory / "fixture.nsi").write_text(template.replace("@VERSION@", version).replace("@NONCE@", nonce),
                                            encoding="utf8")
    (directory / "placeholder.txt").write_text("inert", encoding="ascii")
    subprocess.run([NSIS, "/V2", "/NOCONFIG", "/INPUTCHARSET", "UTF8", "fixture.nsi"],
                   cwd=directory, check=True, timeout=30)
    print(f"{version}: {len(files)} inert payload files", flush=True)
    return version, files


class Scenario:
    def __init__(self, root, name, nonce):
        self.root = root / name
        self.root.mkdir()
        self.beta = self.root / "machine/NineKeyTsfBeta"
        self.state = self.root / "fixture.ini"
        self.config = configparser.ConfigParser(interpolation=None)
        self.config["fixture"] = {"id": nonce}
        self.config["user"] = {"enabled": "0"}
        self.protected = [self.root / name for name in (
            "machine/NineKeyTsf/v2.1.1/NineKeyTip.dll",
            "local/NineKeyTsf/profile/luna_pinyin.userdb/test",
            "local/NineKeyTsfBeta/profile/luna_pinyin.userdb/test",
            "local/NineKeyTsfBeta/profile/nine_key_alias.userdb/test",
            "local/NineKeyTsfBeta/profile/nine_key_phrases.txt",
            "local/NineKeyTsfBeta/efficiency-v1.bin")]
        for file in self.protected:
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(nonce, encoding="ascii")
        self.nonce = nonce

    def invoke(self, package, mode="install", fault=""):
        version, _ = package
        self.config["fixture"]["fault"] = fault
        self.config.remove_section("calls")
        with self.state.open("w", encoding="utf16") as f:
            self.config.write(f, space_around_delimiters=False)
        exe = self.root / (version + ".exe")
        if not exe.exists():
            shutil.copyfile(self.root.parent / version / "flow.exe", exe)
        code = subprocess.run([exe, "/" + mode], cwd=self.root, timeout=45,
                              creationflags=subprocess.CREATE_NO_WINDOW).returncode
        self.config.clear()
        self.config.read(self.state, encoding="utf16")
        assert self.config["fixture"]["id"] == self.nonce
        assert all(f.read_text(encoding="ascii") == self.nonce for f in self.protected)
        assert code in (0, 1, 2), f"Unexpected return {code}"
        self.calls = set(self.config["calls"]) if "calls" in self.config else set()
        self.enabled = self.config["user"]["enabled"] == "1"
        print(f"{self.root.name}\t{version}\t{mode}\t{fault or '-'}\t{code}\t{int(self.enabled)}\t"
              f"{','.join(sorted(self.calls))}", flush=True)
        return code

    def installed(self, package):
        version, files = package
        runtime = self.beta / ("v" + version)
        assert {p.relative_to(runtime) for p in runtime.rglob("*") if p.is_file()} == files
        assert self.config["APP"]["displayversion"] == version
        assert self.config["APP"]["installlocation"] == str(self.beta)
        assert self.config["tip"]["path"] == str(runtime / "NineKeyTip-ui.dll")
        uninstaller = runtime / "Uninstall.exe" if Path("Uninstall.exe") in files else self.beta / "Uninstall.exe"
        assert uninstaller.exists()
        assert self.config["APP"]["uninstallstring"].strip('"') == str(uninstaller)
        return runtime


def main(work, baseline):
    if not __debug__ or os.name != "nt" or not NSIS.is_file():
        raise RuntimeError("Use normal Python on Windows with the prepared NSIS compiler")
    work = work.resolve()
    if not re.match(r"^[a-zA-Z]:\\", str(work)) or len(str(work)) > 125:
        raise ValueError("Use a new short local test path")
    for var in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)"):
        if var in os.environ and work.is_relative_to(Path(os.environ[var]).resolve()):
            raise ValueError("Use a disposable directory outside the application directories")
    work.mkdir()
    nonce = uuid.uuid4().hex
    old = build(work, nonce, "v2.2.0-beta.1")
    new = build(work, nonce, "v2.2.0-beta.12" if baseline else None)
    failures = []

    def expect(success, description):
        if not success:
            print("FAIL", description, flush=True)
            failures.append(description)

    test = Scenario(work, "switch", nonce)
    assert not test.invoke(old)
    test.installed(old)
    assert test.invoke(new) and not test.calls
    test.installed(old)
    assert not test.invoke(old, "remove") and not test.enabled and not test.beta.exists()
    assert not test.invoke(new) and test.enabled
    runtime = test.installed(new)
    if not baseline:
        assert test.config["APP"]["installgeneration"] == "1"
    assert test.invoke(old, "remove") and not test.calls
    test.installed(new)
    # Identical retry should not overwrite an in-use DLL.
    dll = runtime / "NineKeyTip-ui.dll"
    dll.write_bytes(b"sentinel")
    assert not test.invoke(new) and dll.read_bytes() == b"sentinel"
    if not baseline:
        assert test.config["APP"]["installgeneration"] == "2"
        del test.config["APP"]["installgeneration"]
        assert not test.invoke(new) and test.config["APP"]["installgeneration"] == "1"
    assert not test.invoke(new, "remove") and not test.enabled and not test.beta.exists()
    assert "APP" not in test.config and "tip" not in test.config

    if not baseline:
        test = Scenario(work, "reboot", nonce)
        old_path = test.beta / "Uninstall.exe"
        old_path.parent.mkdir(parents=True)
        old_path.write_bytes(b"queued-by-beta1")
        assert not test.invoke(new)
        runtime = test.installed(new)
        assert old_path.read_bytes() == b"queued-by-beta1"
        assert not test.invoke(new, "remove")
        runtime.mkdir(parents=True, exist_ok=True)
        icon = runtime / "Uninstall.exe"
        icon.write_bytes(b"pending-removal")
        assert test.invoke(new) and not test.calls and not test.enabled
        assert icon.read_bytes() == b"pending-removal"

    faults = ["cancel", "check", "register", "metadata", "enable"]
    if not baseline:
        faults.append("generation")
    for fault in faults:
        test = Scenario(work, "setup-" + fault, nonce)
        assert test.invoke(new, fault=fault) and not test.enabled
        if fault == "enable":
            test.installed(new)
        else:
            assert "APP" not in test.config and "tip" not in test.config
        assert not test.invoke(new) and test.enabled
        test.installed(new)

    for fault in (["metadata"] if baseline else ["metadata", "generation"]):
        test = Scenario(work, "retry-" + fault, nonce)
        assert not test.invoke(new) and test.enabled
        previous = dict(test.config["APP"])
        rc = test.invoke(new, fault=fault)
        retained = (rc and test.enabled and "enable" not in test.calls and "unregister" not in test.calls
                    and dict(test.config["APP"]) == previous)
        expect(retained, "Failed retry removed the existing registration: " + fault)
        if retained:
            test.installed(new)
            assert not test.invoke(new) and test.enabled
            test.installed(new)

    test = Scenario(work, "lost-model", nonce)
    assert not test.invoke(new)
    model = test.installed(new) / "shared/wanxiang-lts-zh-hans.gram"
    model.unlink()
    rc = test.invoke(new)
    expect(model.exists() or (rc and "enable" not in test.calls), "Missing model falsely reported successful")

    for fault in ("disable", "cancel", "unregister", "partial", "stale", "delete"):
        test = Scenario(work, "remove-" + fault, nonce)
        assert not test.invoke(new)
        rc = test.invoke(new, "remove", fault)
        if fault == "disable":
            assert test.enabled and "unregister" not in test.calls
        if fault == "cancel":
            assert not test.enabled and "unregister" not in test.calls
            assert not test.invoke(new) and test.enabled
        retryable = (rc and "APP" in test.config and
                     Path(test.config["APP"]["uninstallstring"].strip('"')).is_file())
        expect(retryable, "Failed uninstall lost its recovery entry: " + fault)
        if retryable:
            assert not test.invoke(new, "remove") and not test.enabled and not test.beta.exists()
    if failures:
        raise SystemExit(f"{len(failures)} failed checks")
    print("All fixture scenarios passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("--baseline", action="store_true", help="use the frozen Beta.12 script")
    args = parser.parse_args()
    main(args.work, args.baseline)
