import io
import json
import tempfile
import contextlib
import hashlib
import subprocess
import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from zipfile import ZipFile
import xml.etree.ElementTree as ET

import bundle
import request as r
import script

TAG = "v0.16.126"
WAIT = "WaitingForApproval"
STATE = dict(run=123, job=456, sha="a" * 40, TAG=TAG, submitted=100, deadline=1900)
ORIGIN = {
    "repositoryData": {"url": r.URL, "commitId": STATE["sha"]},
    "buildData": {"url": r.URL + "/actions/runs/123/job/456"},
}


def response(status):
    return dict(
        status=status,
        workflowStatus="Processing" if status == "InProgress" else status,
        malwareScanningStatus="Completed",
        origin=ORIGIN,
        isFinalStatus=status == "Completed",
    )


class Signing(unittest.TestCase):
    def simulate(self, *statuses, alert=None, deadline=30):
        now = [0]
        state = STATE.copy()
        events = iter(statuses)
        alert = alert or Mock(return_value="receipt")
        state["result"] = r.poll(
            state,
            lambda _: response(next(events)),
            alert,
            deadline,
            lambda: now[0],
            lambda delay: now.__setitem__(0, now[0] + delay),
        )
        return state, alert, now[0]

    def test_automatic(self):
        state, alert, elapsed = self.simulate(WAIT, WAIT, "Completed", deadline=60)
        self.assertEqual(elapsed, 30)
        alert.assert_called_once()
        r.eligible(state, False, 2000)
        with self.assertRaises(ValueError):
            r.eligible(state, True, 2000)

    def test_completion_response_crosses_deadline(self):
        for received in (1799.99, 1800, 1800.01):
            with self.subTest(received=received):
                now = 1799.9
                state = STATE.copy()

                def read(_):
                    nonlocal now
                    self.assertLess(now, r.WINDOW)
                    now = received
                    return response("Completed")

                if received < r.WINDOW:
                    self.assertEqual(
                        r.poll(state, read, Mock(), r.WINDOW, lambda: now), "ready"
                    )
                else:
                    with self.assertRaisesRegex(ValueError, "before the deadline"):
                        r.poll(state, read, Mock(), r.WINDOW, lambda: now)

    def test_slow_alert_requires_fresh_pending_status(self):
        now = 1799

        def alert(_):
            nonlocal now
            now = 1801
            return "receipt"

        read = Mock(side_effect=[response(WAIT), response("Completed")])
        with self.assertRaisesRegex(ValueError, "before the deadline"):
            r.poll(STATE.copy(), read, alert, r.WINDOW, lambda: now, Mock())
        self.assertEqual(read.call_count, 2)

    def test_timeout_then_resume(self):
        state, alert, elapsed = self.simulate("InProgress", WAIT, WAIT)
        self.assertEqual(elapsed, 30)
        state["checked"] = 1900
        r.eligible(state, True, 1901)
        self.assertEqual(r.status(response("Completed")), "Completed")
        alert.assert_called_once()
        with self.assertRaises(ValueError):
            r.eligible(state, True, 1899)
        with self.assertRaises(ValueError):
            r.eligible(dict(state, checked=1899), True, 1901)

    def test_immediate(self):
        state, alert, elapsed = self.simulate("Completed")
        self.assertEqual((state["result"], elapsed), ("ready", 0))
        alert.assert_not_called()

    @patch.object(r.notify, "send")
    def test_approval_message(self, send):
        portal = "https://app.signpath.io/Web/oss/SigningRequests/123"
        r.alert(dict(STATE, request="123", portal=portal))
        send.assert_called_once_with(
            "ascii-chat v0.16.126: approve Windows signing",
            "v0.16.126 aaaaaaaaaa amd64 + arm64 123 https://github.com/zfogg/ascii-chat/actions/runs/123",
            portal,
        )

    def test_rate_limit_at_deadline(self):
        limit = r.urllib.error.HTTPError(
            "local", 429, "limited", {"Retry-After": "60"}, None
        )
        with self.assertRaisesRegex(ValueError, "Rate limited"):
            r.poll({}, Mock(side_effect=limit), Mock(), 10, lambda: 0)

    def test_no_alert_during_resume(self):
        state = dict(STATE, notification="already sent")
        alert = Mock()
        self.assertEqual(r.poll(state, lambda _: response(WAIT), alert, 0), "deferred")
        alert.assert_not_called()

    @patch.object(r, "summary")
    def test_notification_failure(self, summary):
        state, alert, _ = self.simulate(
            WAIT, WAIT, WAIT, alert=Mock(side_effect=TimeoutError)
        )
        alert.assert_called_once()
        summary.assert_called_once()
        self.assertEqual(state["result"], "deferred")

    def test_failures(self):
        for value in (
            "Denied",
            "Failed",
            "Canceled",
            "Unknown",
            "WaitingForArtifactUpload",
        ):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.simulate(value)
        with self.assertRaises(ValueError):
            r.status(dict(response(WAIT), malwareScanningStatus="DetectedMalware"))
        with self.assertRaises(TimeoutError):
            r.poll({}, Mock(side_effect=TimeoutError), Mock(), 0)

    def test_origin(self):
        for change in (dict(sha="b" * 40), dict(job=457), dict(run=124)):
            with self.assertRaises(ValueError):
                r.check_origin(dict(STATE, **change), response(WAIT))

    @patch.dict(r.env, API_TOKEN="fixture")
    @patch("urllib.request.build_opener")
    def test_wrong_id(self, opener):
        opener.return_value.open.return_value.__enter__.return_value = io.BytesIO(
            json.dumps({"signingRequestId": "unexpected"}).encode()
        )
        with self.assertRaisesRegex(ValueError, "request ID"):
            r.api(
                dict(
                    STATE, ORG="fixture", request="00000000-0000-0000-0000-000000000001"
                )
            )

    @patch.object(r, "gh")
    def test_missing_and_expired(self, gh):
        with self.assertRaises(ValueError):
            r.unique([])
        with self.assertRaises(ValueError):
            r.unique([1, 2])
        gh.return_value = {
            "total_count": 1,
            "artifacts": [{"name": "release-source", "expired": True}],
        }
        with self.assertRaises(ValueError):
            r.artifacts(1)

    @patch.dict(r.env, GITHUB_RUN_ID="2")
    @patch.object(r, "gh")
    def test_repeated_resume(self, gh):
        gh.side_effect = [
            {
                "workflow_runs": [
                    dict(id=1, display_title="Complete " + TAG, conclusion="success")
                ]
            },
            {"jobs": [dict(name="finish / verify (amd64)", conclusion="success")]},
        ]
        with self.assertRaises(ValueError):
            r.no_previous_completion(TAG)

    def test_serialized(self):
        folder = Path(__file__).resolve().parents[2] / ".github/workflows"
        for name, expression in [
            ("release", "github.ref_name"),
            ("complete-release", "inputs.tag"),
        ]:
            workflow = (folder / (name + ".yml")).read_text(encoding="utf8")
            self.assertIn(
                "group: release-$"
                + "{{ "
                + expression
                + " }}\n  cancel-in-progress: false",
                workflow,
            )

    def test_tags(self):
        for tag in ("v01.2.3", "v1.2.3\n", "v1.2.3-beta", "1.2.3", "v1/2/3", "v١.2.3"):
            with self.assertRaises(ValueError):
                bundle.version(tag)

    def test_scripts(self):
        signed = (
            b"foo\r\n# SIG # Begin signature block\r\n# SIG # End signature block\r\n"
        )
        script.check(b"foo\n", signed)
        with self.assertRaises(ValueError):
            script.check(b"bar", signed)

    def test_xml_contract(self):
        root = (
            ET.parse(Path(__file__).with_name("windows.xml"))
            .getroot()
            .find("{*}zip-file")
        )
        actual = {}
        for item in root:
            name = item.attrib["path"].replace("$" + "{version}", TAG[1:])
            actual[name] = [c.attrib["path"] for c in item if "path" in c.attrib]
            self.assertEqual(item.attrib["min-matches"], item.attrib["max-matches"])
        expected = bundle.inventory(TAG)
        expected["ascii-chat-0.16.126-Windows-amd64.msi"] = expected[
            "ascii-chat-0.16.126-Windows-amd64.zip"
        ]
        self.assertEqual(actual, expected)

    def test_inventory(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            for name, files in bundle.inventory(TAG).items():
                if name.endswith(".zip"):
                    with ZipFile(root / name, "w") as z:
                        for file in files:
                            z.writestr(file, b"payload")
                        if name.startswith("lib"):
                            z.writestr("lib/libasciichat.a", b"archive")
                            z.writestr("lib/asciichat.lib", b"import")
                else:
                    (root / name).write_bytes(b"fixture")
            bundle.manifest(root, TAG)
            with ZipFile(next(root.glob("*.zip")), "a") as z:
                z.writestr("extra.DLL", b"untrusted")
            with self.assertRaises(ValueError):
                bundle.manifest(root, TAG)


def archive(files):
    buf = io.BytesIO()
    with ZipFile(buf, "w") as z:
        for path, payload in files.items():
            z.writestr(path, payload)
    return buf.getvalue()


class Retrieve(unittest.TestCase):
    """Exercise the real checkpoint reader with in-memory API and Actions responses."""

    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(
            contextlib.chdir(stack.enter_context(tempfile.TemporaryDirectory()))
        )
        self.config = dict(
            TAG=TAG,
            POLICY="test-signing",
            ORG="b6d868b5-4194-425a-b383-ecdeabe37eb4",
            CONFIG="windows-release",
            PROJECT="ascii-chat",
            PIN=hashlib.sha1(b"certificate").hexdigest().upper(),
        )
        stack.enter_context(
            patch.dict(
                r.env,
                self.config,
                GITHUB_REPOSITORY=r.REPO,
                GITHUB_RUN_ID="234",
                GITHUB_EVENT_NAME="workflow_dispatch",
                GITHUB_RUN_ATTEMPT="1",
                GITHUB_REF="refs/heads/master",
                GITHUB_OUTPUT="out",
            )
        )
        stack.enter_context(contextlib.redirect_stdout(io.StringIO()))
        unsigned, signed = {}, {}
        root = Path("bundle")
        root.mkdir()
        for name, paths in bundle.inventory(TAG).items():
            if name.endswith(".zip"):
                static = (
                    {"lib/libasciichat.a": b"a", "lib/asciichat.lib": b"b"}
                    if name.startswith("lib")
                    else {}
                )
                unsigned[name] = archive(
                    {
                        **static,
                        **{
                            p: (b"source" if p.endswith(".ps1") else b"original")
                            for p in paths
                        },
                    }
                )
                signed[name] = archive(
                    {
                        **static,
                        **{
                            p: (
                                b"source\n# SIG # Begin signature block\n# SIG # End signature block"
                                if p.endswith(".ps1")
                                else b"signed"
                            )
                            for p in paths
                        },
                    }
                )
            else:
                unsigned[name] = b"source"
                signed[name] = (
                    b"source\n# SIG # Begin signature block\n# SIG # End signature block"
                )
            (root / name).write_bytes(unsigned[name])
        self.data = {
            "": response("Completed"),
            "/UnsignedArtifact": archive(unsigned),
            "/SignedArtifact": archive(signed),
            "/X509Certificate": b"certificate",
        }
        items = {k: [k, "digest"] for k in r.INPUTS}
        assets = {
            name + ".sh": [name, hashlib.sha256(b"original").hexdigest()]
            for name in items
            if not name.startswith("release-windows-") and name != "release-man1"
        }
        self.record = dict(
            STATE,
            **{k: v for k, v in self.config.items() if k != "TAG"},
            object="annotated",
            result="deferred",
            last=WAIT,
            checked=1900,
            inputs=items,
            unsigned=bundle.manifest(root, TAG),
            assets=assets,
            request="original",
            portal="https://app.signpath.io/Web/b6d868b5-4194-425a-b383-ecdeabe37eb4/SigningRequests/original",
            artifact=[
                42,
                "sha256:" + hashlib.sha256(self.data["/UnsignedArtifact"]).hexdigest(),
            ],
        )

        def fetch(item):
            files = (
                {"record.json": json.dumps(self.record)}
                if item[0] == "record"
                else {item[0] + ".sh": b"original"}
            )
            return ZipFile(io.BytesIO(archive(files)))

        self.items = {
            **items,
            "unsigned-windows": self.record["artifact"],
            "signing-record": ["record"],
        }
        for name, value in dict(
            source=Mock(return_value=("annotated", STATE["sha"])),
            original=Mock(
                return_value=dict(id=123, conclusion="success", head_sha=STATE["sha"])
            ),
            artifacts=lambda _: self.items.copy(),
            fetch=fetch,
            api=Mock(side_effect=lambda state, suffix="": self.data[suffix]),
            no_previous_completion=Mock(),
            gh=Mock(side_effect=subprocess.CalledProcessError(1, "gh", b"404")),
        ).items():
            stack.enter_context(patch.object(r, name, value))

    def test_resume(self):
        r.retrieve()
        self.assertIn("ready=true", Path("out").read_text())
        self.assertTrue(
            all(call.args[0]["request"] == "original" for call in r.api.call_args_list)
        )
        for name in self.record["assets"]:
            self.assertEqual((Path("release-assets") / name).read_bytes(), b"original")

    def test_automatic(self):
        self.record.update(last="Completed", result="ready")
        with patch.dict(
            r.env,
            GITHUB_EVENT_NAME="push",
            GITHUB_REF="refs/tags/" + TAG,
            GITHUB_RUN_ID="123",
        ):
            self.test_resume()

    def test_moved_tag(self):
        self.record["object"] = "moved"
        with self.assertRaises(ValueError):
            r.retrieve()
        r.api.assert_not_called()

    def test_changed_certificate(self):
        self.data["/X509Certificate"] = b"different"
        with self.assertRaises(ValueError):
            r.retrieve()

    def test_missing_original(self):
        del self.items["release-source"]
        with self.assertRaises(ValueError):
            r.retrieve()

    def test_tampered_bundle(self):
        self.data["/UnsignedArtifact"] = b"different"
        with self.assertRaises(ValueError):
            r.retrieve()

    def test_repeated_publication(self):
        r.gh.side_effect = None
        with self.assertRaisesRegex(ValueError, "already exists"):
            r.retrieve()

    def test_wrong_tag_and_sha(self):
        r.source.return_value = ("annotated", "b" * 40)
        with self.assertRaisesRegex(
            ValueError, "Tag, configuration, origin or input changed"
        ):
            r.retrieve()
        r.api.assert_not_called()

    def test_wrong_request_id_on_resume(self):
        def mismatched_api(state, suffix=""):
            if suffix == "":
                raise ValueError("Unexpected request ID, portal or resubmission")
            return self.data[suffix]

        r.api.side_effect = mismatched_api
        with self.assertRaisesRegex(ValueError, "request ID"):
            r.retrieve()

    def test_missing_nested_signature(self):
        for target_zip, inner_path in [
            (f"ascii-chat-{TAG[1:]}-Windows-amd64.zip", "bin/ascii-chat.exe"),
            (f"libasciichat-{TAG[1:]}-Windows-amd64.zip", "bin/asciichat.dll"),
            (f"ascii-chat-{TAG[1:]}-Windows-arm64.zip", "bin/ascii-chat.exe"),
            (f"libasciichat-{TAG[1:]}-Windows-arm64.zip", "bin/asciichat.dll"),
            (
                f"ascii-chat-{TAG[1:]}-Windows-amd64.zip",
                "doc/completions/ascii-chat.ps1",
            ),
        ]:
            with self.subTest(zip=target_zip, inner=inner_path):
                with ZipFile(io.BytesIO(self.data["/UnsignedArtifact"])) as uz:
                    orig_outer = {n: uz.read(n) for n in uz.namelist()}
                with ZipFile(io.BytesIO(self.data["/SignedArtifact"])) as sz:
                    signed_outer = {n: sz.read(n) for n in sz.namelist()}
                with ZipFile(io.BytesIO(orig_outer[target_zip])) as uz_in:
                    orig_bytes = uz_in.read(inner_path)
                with ZipFile(io.BytesIO(signed_outer[target_zip])) as sz_in:
                    patched_inner = {n: sz_in.read(n) for n in sz_in.namelist()}
                patched_inner[inner_path] = orig_bytes
                signed_outer[target_zip] = archive(patched_inner)
                old_signed = self.data["/SignedArtifact"]
                self.data["/SignedArtifact"] = archive(signed_outer)
                try:
                    with self.assertRaisesRegex(
                        ValueError, "Unchanged signing target|PowerShell content"
                    ):
                        r.retrieve()
                finally:
                    self.data["/SignedArtifact"] = old_signed
                    if Path("release-assets").exists():
                        import shutil

                        shutil.rmtree("release-assets")

    def test_changed_unsigned_member_rejected(self):
        target_zip = f"libasciichat-{TAG[1:]}-Windows-amd64.zip"
        with ZipFile(io.BytesIO(self.data["/SignedArtifact"])) as sz:
            signed_outer = {n: sz.read(n) for n in sz.namelist()}
        with ZipFile(io.BytesIO(signed_outer[target_zip])) as sz_in:
            patched_inner = {n: sz_in.read(n) for n in sz_in.namelist()}
        patched_inner["lib/libasciichat.a"] = b"tampered-static-lib"
        signed_outer[target_zip] = archive(patched_inner)
        self.data["/SignedArtifact"] = archive(signed_outer)
        with self.assertRaisesRegex(ValueError, "Changed unsigned member"):
            r.retrieve()

    def test_final_checksums_reflect_signed_bytes(self):
        r.retrieve()
        sums = {}
        for line in (
            (Path("release-assets") / "SHA256SUMS")
            .read_text(encoding="ascii")
            .splitlines()
        ):
            digest, name = line.split("  ", 1)
            sums[name] = digest
        for name in bundle.inventory(TAG):
            self.assertIn(name, sums)
            self.assertNotEqual(sums[name], self.record["unsigned"][name])
            actual = hashlib.sha256(
                (Path("release-assets") / name).read_bytes()
            ).hexdigest()
            self.assertEqual(sums[name], actual)
        for name in self.record["assets"]:
            self.assertEqual(sums[name], self.record["assets"][name][1])
        self.assertTrue(Path("signing-cert.der").is_file())
        self.assertEqual(
            hashlib.sha1(Path("signing-cert.der").read_bytes()).hexdigest().upper(),
            self.config["PIN"],
        )

    def test_pending_on_resume_exits_without_ready(self):
        self.data[""] = response(WAIT)
        with patch.object(r, "summary") as summ:
            r.retrieve()
        summ.assert_called_once()
        self.assertFalse(Path("out").exists())

    def test_rejected_on_resume_fails(self):
        for bad in ("Denied", "Failed", "Canceled"):
            with self.subTest(status=bad):
                self.data[""] = response(bad)
                with self.assertRaisesRegex(
                    ValueError, "Unknown or failed signing stage|Signing blocked"
                ):
                    r.retrieve()

    def test_test_mode_refuses_release_policy(self):
        with patch.dict(r.env, POLICY="release-signing"):
            with self.assertRaisesRegex(ValueError, "test-signing"):
                r.test_prepare()
