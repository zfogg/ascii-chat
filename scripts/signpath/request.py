"""Original run and request binding for Windows release signing."""

import hashlib
import json
import os
import re
import shutil
import ssl
import subprocess
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from uuid import UUID
from zipfile import ZipFile

import notify
import script
from bundle import manifest, members, require, version

env = os.environ
REPO = "zfogg/ascii-chat"
URL = "https://github.com/" + REPO
WINDOW = 1800
PENDING = {"InProgress", "WaitingForApproval"}
INPUTS = {
    "release-source",
    "release-man1",
    "release-windows-amd64",
    "release-windows-arm64",
    "release-linux-ubuntu-latest",
    "release-linux-ubuntu-24.04-arm",
    "release-macos-macos-26-intel",
    "release-macos-macos-latest",
}


def output(key, value):
    with open(env["GITHUB_OUTPUT"], "a") as f:
        print(f"{key}={value}", file=f)


def summary(message):
    print(message)
    with open(env["GITHUB_STEP_SUMMARY"], "a") as f:
        print(message, file=f)


def gh(path, binary=False):
    data = subprocess.check_output(["gh", "api", f"repos/{REPO}/{path}"])
    return data if binary else json.loads(data)


def unique(items):
    items = list(items)
    require(len(items) == 1, "Missing or ambiguous original run, job or artifact")
    return items[0]


def configuration():
    require(env["GITHUB_REPOSITORY"] == REPO, "Wrong repository")
    require(
        env["ORG"] == "b6d868b5-4194-425a-b383-ecdeabe37eb4",
        "Expected Foundation organization",
    )
    require(
        re.fullmatch("[0-9A-F]{40}", env["PIN"]),
        "Configure uppercase SHA1 certificate thumbprint",
    )
    require(
        env["POLICY"] in ("test-signing", "release-signing") and env["PROJECT"],
        "Unknown project/policy",
    )
    version(env["TAG"])
    return {k: env[k] for k in ("TAG", "ORG", "CONFIG", "POLICY", "PROJECT", "PIN")}


def source(tag):
    obj = gh("git/ref/tags/" + tag)["object"]
    require(obj["type"] == "tag", "Annotated tag required")
    target = gh("git/tags/" + obj["sha"])
    require(
        target["tag"] == tag and target["object"]["type"] == "commit",
        "Wrong tag target",
    )
    sha = target["object"]["sha"]
    require(
        gh(f"compare/{sha}...master")["status"] in ("ahead", "identical"),
        "Not on master",
    )
    return obj["sha"], sha


def artifacts(run):
    response = gh(f"actions/runs/{run}/artifacts?per_page=100")
    require(response["total_count"] <= 100, "Ambiguous artifact inventory")
    result = {}
    for a in response["artifacts"]:
        name = a["name"]
        if name in INPUTS | {"unsigned-windows", "signing-record"}:
            require(
                name not in result and not a["expired"] and a["digest"],
                f"Invalid or expired {name}",
            )
            result[name] = [a["id"], a["digest"]]
    return result


def fetch(item):
    aid, digest = item
    data = gh(f"actions/artifacts/{aid}/zip", True)
    require(
        "sha256:" + sha256(data).hexdigest() == digest, f"Changed GitHub artifact {aid}"
    )
    return ZipFile(BytesIO(data))


def original(tag):
    result = gh(
        f"actions/workflows/release.yml/runs?event=push&head_sha={source(tag)[1]}&per_page=100"
    )
    require(result["total_count"] <= 100, "Ambiguous release history")
    run = unique(r for r in result["workflow_runs"] if r["head_branch"] == tag)
    require(
        run["path"] == ".github/workflows/release.yml"
        and run["run_attempt"] == 1
        and run["head_repository"]["full_name"] == REPO,
        "Untrusted run or retry. Reconcile in SignPath.",
    )
    return run


def prepare():
    state = configuration()
    tag = state["TAG"]
    run = original(tag)
    obj, sha = source(tag)
    require(
        str(run["id"]) == env["GITHUB_RUN_ID"]
        and run["head_sha"] == sha == env["GITHUB_SHA"]
        and obj == env["OBJECT"],
        "Source changed or duplicate submission",
    )
    inputs = artifacts(run["id"])
    require(inputs.keys() == INPUTS, "Missing packages or previous signing attempt")
    assets = {}
    for name in sorted(INPUTS):
        if name.startswith("release-windows-") or name == "release-man1":
            continue
        directory = Path("inputs") / name
        files = list(directory.iterdir())
        require(files, f"Empty build artifact {name}")
        for path in files:
            require(
                path.is_file() and path.name not in assets, f"Duplicate asset {path}"
            )
            assets[path.name] = [name, sha256(path.read_bytes()).hexdigest()]
    state["assets"] = assets
    root = Path("bundle")
    root.mkdir()
    shutil.copyfile("web/www/install.ps1", root / "install.ps1")
    for script in ("ascii-chat-install.ps1", "libasciichat-install.ps1"):
        shutil.copyfile(
            f"deploy/package-managers/chocolatey/{script}.tmpl", root / script
        )
    for arch in ["amd64", "arm64"]:
        for p in Path("inputs/release-windows-" + arch).iterdir():
            require(not (root / p.name).exists(), "Duplicate package")
            shutil.copyfile(p, root / p.name)
    state.update(
        run=run["id"], sha=sha, object=obj, inputs=inputs, unsigned=manifest(root, tag)
    )
    Path("prepared.json").write_text(json.dumps(state))
    output("version", version(tag))


def submitted_at(state):
    url = f"https://app.signpath.io/Api/v1/{state['ORG']}/SigningRequests"
    req = urllib.request.Request(
        url, headers={"Authorization": "Bearer " + env["API_TOKEN"]}
    )
    with urllib.request.build_opener(NoRedirect).open(req, timeout=10) as response:
        entries = json.load(response)["signingRequests"]
    row = unique(r for r in entries if r["signingRequestId"] == state["request"])
    return datetime.fromisoformat(row["submittedAt"].replace("Z", "+00:00")).timestamp()


def api(state, suffix=""):
    rid = str(UUID(state["request"]))
    url = f"https://app.signpath.io/Api/v1/{state['ORG']}/SigningRequests/{rid}"
    req = urllib.request.Request(
        url + suffix, headers={"Authorization": "Bearer " + env["API_TOKEN"]}
    )
    # Never forward credentials to a redirected host.
    opener = urllib.request.build_opener(NoRedirect)
    with opener.open(req, timeout=90 if suffix else 10) as resp:
        if suffix:
            return resp.read()
        data = json.load(resp)
    require(
        data["signingRequestId"] == rid
        and data["webLink"] == state["portal"]
        and not data.get("originalSigningRequestLink"),
        "Unexpected request ID, portal or resubmission",
    )
    require(
        data["projectSlug"] == state["PROJECT"]
        and data["signingPolicySlug"] == state["POLICY"]
        and data["artifactConfigurationSlug"] == state["CONFIG"]
        and data["unsignedArtifactLink"].lower() == (url + "/UnsignedArtifact").lower()
        and data["parameters"]["version"] == version(state["TAG"]),
        "Request identity mismatch",
    )
    return data


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def check_origin(state, data):
    origin = data["origin"]
    print("SIGNPATH_ORIGIN:", json.dumps(origin, sort_keys=True))
    repo = origin["repositoryData"]
    run = f"{URL}/actions/runs/{state['run']}"
    require(
        repo["url"].removesuffix(".git") == URL
        and repo["commitId"] == state["sha"]
        and origin["buildData"]["url"] in (run, run + "/job/" + str(state["job"])),
        "SignPath did not verify the expected GitHub source and build",
    )


def status(data):
    value = data["status"]
    require(
        data["malwareScanningStatus"] in {"Completed", "Pending"}
        and data["workflowStatus"]
        in {
            "Submitted",
            "RetrievingArtifact",
            "WaitingForApproval",
            "QueuedForMalwareScanning",
            "ScanningForMalware",
            "QueuedForProcessing",
            "Processing",
            "Completed",
        }
        and (value != "Completed" or data["malwareScanningStatus"] == "Completed"),
        "Unknown or failed signing stage or malware scan",
    )
    require(
        value in PENDING | {"Completed"}
        and data["isFinalStatus"] == (value == "Completed"),
        f"Signing blocked: {value}, {data.get('workflowStatus')}",
    )
    return value


def poll(state, read, alert, deadline, clock=time.monotonic, sleep=time.sleep):
    while True:
        try:
            data = read(state)
            received = clock()
            current = status(data)
        except urllib.error.HTTPError as exc:
            if exc.code != 429:
                raise
            delay = max(10, int(exc.headers.get("Retry-After", "30")))
            require(
                clock() + delay < deadline,
                "Rate limited at deadline. Check request manually",
            )
            sleep(delay)
            continue
        state["last"] = current
        if current == "Completed":
            # The response gives no trusted completion time. A late observation
            # proves neither timely completion nor pending status at cutoff.
            require(
                received < deadline,
                "Cannot prove completion before the deadline. Reconcile the request in SignPath.",
            )
            return "ready"
        if current == "WaitingForApproval" and "notification" not in state:
            state["notification"] = "failed or unknown"
            try:
                state["notification"] = alert(state)
            except Exception:
                summary(
                    "::error::Pushover delivery failed or unknown. Check SignPath email. No retry."
                )
        if received >= deadline:
            check_origin(state, data)
            return "deferred"
        # Notification delivery may have crossed the cutoff. Recheck status then.
        sleep(max(0, min(15, deadline - clock())))


def alert(state):
    run = f"{URL}/actions/runs/{state['run']}"
    return notify.send(
        f"ascii-chat {state['TAG']}: approve Windows signing",
        f"{state['TAG']} {state['sha'][:10]} amd64 + arm64 {state['request']} {run}",
        state["portal"],
    )


def watch():
    state = json.loads(Path("prepared.json").read_text())
    rid = str(UUID(env["REQUEST"]))
    portal = env["PORTAL"]
    require(
        portal.lower().startswith(f"https://app.signpath.io/web/{state['ORG']}/")
        and rid in portal.lower()
        and "?" not in portal
        and "#" not in portal,
        "Unexpected SignPath portal",
    )
    state.update(request=rid, portal=portal)
    submitted = submitted_at(state)
    anchor = time.monotonic()
    elapsed = time.time() - submitted
    require(0 <= elapsed < WINDOW, "Unexpected request submission time")
    deadline = anchor + WINDOW - elapsed
    jobs = gh(f"actions/runs/{state['run']}/jobs?per_page=100")["jobs"]
    job_names = {env["GITHUB_JOB"]}
    if env.get("JOB_NAME"):
        job_names.add(env["JOB_NAME"])
    job = unique(j for j in jobs if j["name"] in job_names)
    state.update(
        job=job["id"],
        request=rid,
        portal=portal,
        submitted=submitted,
        deadline=submitted + WINDOW,
        artifact=[int(env["ARTIFACT"]), "sha256:" + env["DIGEST"]],
    )
    summary(f"Signing request [{rid}]({portal})")
    state["result"] = poll(state, api, alert, deadline)
    if state["result"] == "deferred":
        summary(
            f"Deferred ({state['last']}). Unpublished. Run complete-release.yml after completion."
        )
    state["checked"] = time.time()
    Path("record.json").write_text(json.dumps(state, sort_keys=True, indent=2))
    output("ready", str(state["result"] == "ready").lower())


def eligible(state, resume, now):
    if resume:
        require(
            state["result"] == "deferred"
            and state["last"] in PENDING
            and state["submitted"] + WINDOW
            == state["deadline"]
            <= state["checked"]
            <= now,
            "Only a verified timeout can be resumed",
        )
    else:
        require(
            state["result"] == "ready" and state["last"] == "Completed",
            "No automatic completion",
        )


def no_previous_completion(tag):
    # The shared concurrency group serializes this check with the original release.
    result = gh(
        "actions/workflows/complete-release.yml/runs?event=workflow_dispatch&per_page=100"
    )
    for run in result["workflow_runs"]:
        if (
            run["display_title"] != "Complete " + tag
            or str(run["id"]) == env["GITHUB_RUN_ID"]
        ):
            continue
        if run["conclusion"] == "success":
            jobs = gh(f"actions/runs/{run['id']}/jobs?per_page=100")["jobs"]
            require(
                not any(
                    j["conclusion"] == "success" and "verify (" in j["name"]
                    for j in jobs
                ),
                "This tag has already been verified on resume",
            )


def retrieve():
    config = configuration()
    tag = config["TAG"]
    run = original(tag)
    resume = env["GITHUB_EVENT_NAME"] == "workflow_dispatch"
    require(
        (
            resume
            and env["GITHUB_REF"] == "refs/heads/master"
            and run["conclusion"] == "success"
        )
        or (
            not resume
            and str(run["id"]) == env["GITHUB_RUN_ID"]
            and env["GITHUB_REF"] == "refs/tags/" + tag
        ),
        "Wrong original run or untrusted ref",
    )
    items = artifacts(run["id"])
    require(
        items.keys() == INPUTS | {"unsigned-windows", "signing-record"},
        "Missing or expired checkpoint or original build. Do not rebuild",
    )
    with fetch(items.pop("signing-record")) as record:
        state = json.loads(record.read("record.json"))
    require(
        all(state[k] == v for k, v in config.items())
        and state["run"] == run["id"]
        and source(tag) == (state["object"], state["sha"])
        and state["sha"] == run["head_sha"]
        and state["artifact"] == items.pop("unsigned-windows")
        and state["inputs"] == items,
        "Tag, configuration, origin or input changed",
    )
    eligible(state, resume, time.time())
    if resume:
        require(
            env["GITHUB_RUN_ATTEMPT"] == "1",
            "Dispatch a fresh resume instead of rerunning",
        )
        no_previous_completion(tag)
    try:
        gh("releases/tags/" + tag)
    except subprocess.CalledProcessError as e:
        require(b"404" in e.output, "Could not check existing release")
    else:
        raise ValueError("Release already exists")
    data = api(state)
    check_origin(state, data)
    if status(data) != "Completed":
        require(resume, "Unexpected request regression")
        summary(
            f"Still {data['status']}. Check {state['portal']} and retry after completion."
        )
        return
    cert = api(state, "/X509Certificate")
    if cert.startswith(b"-----BEGIN"):
        cert = ssl.PEM_cert_to_DER_cert(cert.decode())
    require(
        hashlib.sha1(cert).hexdigest().upper() == state["PIN"], "Unexpected certificate"
    )
    Path("signing-cert.der").write_bytes(cert)
    unsigned = api(state, "/UnsignedArtifact")
    require(
        "sha256:" + sha256(unsigned).hexdigest() == state["artifact"][1],
        "SignPath input mismatch",
    )
    root = Path("release-assets")
    root.mkdir()
    with ZipFile(BytesIO(api(state, "/SignedArtifact"))) as signed:
        for name in members(signed):
            require("/" not in name, "Unexpected signed path")
            (root / name).write_bytes(signed.read(name))
    with ZipFile(BytesIO(unsigned)) as original_zip:
        for name in members(original_zip):
            if name.endswith(".ps1"):
                script.check(original_zip.read(name), (root / name).read_bytes())
            elif name.endswith(".zip"):
                with (
                    ZipFile(BytesIO(original_zip.read(name))) as orig_inner,
                    ZipFile(root / name) as signed_inner,
                ):
                    for inner_name in members(orig_inner):
                        if inner_name.endswith(".ps1"):
                            script.check(
                                orig_inner.read(inner_name),
                                signed_inner.read(inner_name),
                            )
    final = manifest(root, tag)
    require(final.keys() == state["unsigned"].keys(), "Package paths changed")
    for name, digest in final.items():
        if name.endswith((".exe", ".dll", ".ps1", ".msi", ".zip")):
            require(
                digest != state["unsigned"][name], f"Unchanged signing target {name}"
            )
            print(digest, name)
        else:
            require(
                digest == state["unsigned"][name], f"Changed unsigned member {name}"
            )
    remaining = state["assets"].copy()
    for name in sorted(INPUTS):
        if name.startswith("release-windows-") or name == "release-man1":
            continue
        with fetch(items[name]) as archive:
            paths = list(members(archive))
            require(paths, f"Empty {name}")
            for path in paths:
                require(
                    "/" not in path
                    and not (root / path).exists()
                    and "-Windows-" not in path
                    and path.endswith(
                        (".sh", ".asc", ".rpm", ".deb", ".tar.gz", ".pkg")
                    ),
                    f"Invalid asset {path}",
                )
                payload = archive.read(path)
                require(
                    remaining.pop(path) == [name, sha256(payload).hexdigest()],
                    f"Changed {path}",
                )
                (root / path).write_bytes(payload)
    require(not remaining, "Missing original release assets")
    checksums = root / "SHA256SUMS"
    entries = sorted(root.iterdir())
    with checksums.open("w", encoding="ascii", newline="\n") as sums:
        for asset in entries:
            require(
                re.fullmatch(r"[a-zA-Z0-9_.+-]+", asset.name), "Unexpected asset name"
            )
            print(
                sha256(asset.read_bytes()).hexdigest(), asset.name, sep="  ", file=sums
            )
    output("checksums", sha256(checksums.read_bytes()).hexdigest())
    output("sha", state["sha"])
    output("object", state["object"])
    output("ready", "true")


def test_prepare():
    state = configuration()
    require(
        state["POLICY"] == "test-signing",
        "Test signing must use the test-signing policy",
    )
    tag = state["TAG"]
    root = Path("bundle")
    root.mkdir()
    shutil.copyfile("web/www/install.ps1", root / "install.ps1")
    for ps_name in ("ascii-chat-install.ps1", "libasciichat-install.ps1"):
        shutil.copyfile(
            f"deploy/package-managers/chocolatey/{ps_name}.tmpl", root / ps_name
        )
    for arch in ("amd64", "arm64"):
        for p in Path("inputs/test-windows-" + arch).iterdir():
            require(not (root / p.name).exists(), "Duplicate package")
            shutil.copyfile(p, root / p.name)
    state.update(
        run=int(env["GITHUB_RUN_ID"]),
        sha=env["GITHUB_SHA"],
        unsigned=manifest(root, tag),
    )
    Path("prepared.json").write_text(json.dumps(state, sort_keys=True, indent=2))
    output("version", version(tag))


def test_watch_retrieve():
    state = json.loads(Path("prepared.json").read_text())
    require(
        state["POLICY"] == "test-signing",
        "Test signing must use the test-signing policy",
    )
    rid = str(UUID(env["REQUEST"]))
    portal = env["PORTAL"]
    require(
        portal.lower().startswith(f"https://app.signpath.io/web/{state['ORG']}/")
        and rid in portal.lower()
        and "?" not in portal
        and "#" not in portal,
        "Unexpected SignPath portal",
    )
    state.update(request=rid, portal=portal)
    submitted = submitted_at(state)
    anchor = time.monotonic()
    elapsed = time.time() - submitted
    require(0 <= elapsed < WINDOW, "Unexpected request submission time")
    deadline = anchor + WINDOW - elapsed
    jobs = gh(f"actions/runs/{state['run']}/jobs?per_page=100")["jobs"]
    job_names = {env["GITHUB_JOB"]}
    if env.get("JOB_NAME"):
        job_names.add(env["JOB_NAME"])
    job = unique(j for j in jobs if j["name"] in job_names)
    state.update(
        job=job["id"],
        submitted=submitted,
        deadline=submitted + WINDOW,
        artifact=[int(env["ARTIFACT"]), "sha256:" + env["DIGEST"]],
    )
    summary(f"Test signing request [{rid}]({portal})")
    state["result"] = poll(state, api, alert, deadline)
    require(
        state["result"] == "ready",
        f"Test signing did not complete within window ({state['result']})",
    )
    data = api(state)
    check_origin(state, data)
    require(status(data) == "Completed", "Unexpected non-completed test signing status")
    cert = api(state, "/X509Certificate")
    if cert.startswith(b"-----BEGIN"):
        cert = ssl.PEM_cert_to_DER_cert(cert.decode())
    thumbprint = hashlib.sha1(cert).hexdigest().upper()
    require(thumbprint == state["PIN"], "Unexpected certificate")
    Path("signing-cert.der").write_bytes(cert)
    unsigned = api(state, "/UnsignedArtifact")
    require(
        "sha256:" + sha256(unsigned).hexdigest() == state["artifact"][1],
        "SignPath input mismatch",
    )
    root = Path("signed-windows")
    root.mkdir()
    with ZipFile(BytesIO(api(state, "/SignedArtifact"))) as signed:
        for name in members(signed):
            require("/" not in name, "Unexpected signed path")
            (root / name).write_bytes(signed.read(name))
    with ZipFile(BytesIO(unsigned)) as original_zip:
        for name in members(original_zip):
            if name.endswith(".ps1"):
                script.check(original_zip.read(name), (root / name).read_bytes())
            elif name.endswith(".zip"):
                with (
                    ZipFile(BytesIO(original_zip.read(name))) as orig_inner,
                    ZipFile(root / name) as signed_inner,
                ):
                    for inner_name in members(orig_inner):
                        if inner_name.endswith(".ps1"):
                            script.check(
                                orig_inner.read(inner_name),
                                signed_inner.read(inner_name),
                            )
    final = manifest(root, state["TAG"])
    require(final.keys() == state["unsigned"].keys(), "Package paths changed")
    for name, digest in final.items():
        if name.endswith((".exe", ".dll", ".ps1", ".msi", ".zip")):
            require(
                digest != state["unsigned"][name], f"Unchanged signing target {name}"
            )
        else:
            require(
                digest == state["unsigned"][name], f"Changed unsigned member {name}"
            )
    checksums = root / "SHA256SUMS"
    entries = sorted(root.iterdir())
    with checksums.open("w", encoding="ascii", newline="\n") as sums:
        for asset in entries:
            print(
                sha256(asset.read_bytes()).hexdigest(), asset.name, sep="  ", file=sums
            )
    evidence = {
        "tag": state["TAG"],
        "request_id": rid,
        "portal": portal,
        "run_id": state["run"],
        "run_url": f"{URL}/actions/runs/{state['run']}",
        "job_id": state["job"],
        "commit_sha": state["sha"],
        "origin": data["origin"],
        "status": data["status"],
        "workflow_status": data["workflowStatus"],
        "malware_scanning_status": data["malwareScanningStatus"],
        "certificate_thumbprint": thumbprint,
        "unsigned_artifact_id": state["artifact"][0],
        "unsigned_artifact_digest": state["artifact"][1],
        "unsigned_manifest": state["unsigned"],
        "signed_manifest": final,
    }
    Path("evidence.json").write_text(json.dumps(evidence, sort_keys=True, indent=2))
    print(json.dumps(evidence, sort_keys=True, indent=2))
    output("checksums", sha256(checksums.read_bytes()).hexdigest())
    output("request_id", rid)
    output("portal", portal)


if __name__ == "__main__":
    {
        "prepare": prepare,
        "watch": watch,
        "retrieve": retrieve,
        "test-prepare": test_prepare,
        "test-watch-retrieve": test_watch_retrieve,
    }[sys.argv[1]]()
