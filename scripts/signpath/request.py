"""Original run and request binding for Windows release signing."""
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.request
import urllib.error
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from uuid import UUID
from zipfile import ZipFile

import notify
from bundle import manifest, members, require, version

env = os.environ
REPO = "zfogg/ascii-chat"
URL = "https://github.com/" + REPO
WINDOW = 1800
PENDING = {"InProgress", "WaitingForApproval"}
INPUTS = {"release-source", "release-man1", "release-windows-amd64", "release-windows-arm64",
          "release-linux-ubuntu-24.04", "release-linux-ubuntu-24.04-arm",
          "release-macos-macos-15-intel", "release-macos-macos-26"}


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
    require(re.fullmatch("[0-9A-F]{40}", env["PIN"]), "Configure uppercase SHA1 certificate thumbprint")
    require(env["POLICY"] in ("test-signing", "release-signing") and env["PROJECT"], "Unknown project/policy")
    version(env["TAG"])
    return {k: env[k] for k in ("TAG", "ORG", "CONFIG", "POLICY", "PROJECT", "PIN")}


def source(tag):
    obj = gh("git/ref/tags/" + tag)["object"]
    require(obj["type"] == "tag", "Annotated tag required")
    target = gh("git/tags/" + obj["sha"])
    require(target["tag"] == tag and target["object"]["type"] == "commit", "Wrong tag target")
    sha = target["object"]["sha"]
    require(gh(f"compare/{sha}...master")["status"] in ("ahead", "identical"), "Not on master")
    return obj["sha"], sha


def artifacts(run):
    response = gh(f"actions/runs/{run}/artifacts?per_page=100")
    require(response["total_count"] <= 100, "Ambiguous artifact inventory")
    result = {}
    for a in response["artifacts"]:
        name = a["name"]
        if name in INPUTS | {"unsigned-windows", "signing-record"}:
            require(name not in result and not a["expired"] and a["digest"], f"Invalid or expired {name}")
            result[name] = [a["id"], a["digest"]]
    return result


def fetch(item):
    aid, digest = item
    data = gh(f"actions/artifacts/{aid}/zip", True)
    require("sha256:" + sha256(data).hexdigest() == digest, f"Changed GitHub artifact {aid}")
    return ZipFile(BytesIO(data))


def original(tag):
    result = gh(f"actions/workflows/release.yml/runs?event=push&head_sha={source(tag)[1]}&per_page=100")
    require(result["total_count"] <= 100, "Ambiguous release history")
    run = unique(r for r in result["workflow_runs"] if r["head_branch"] == tag)
    require(run["path"] == ".github/workflows/release.yml" and run["run_attempt"] == 1
            and run["head_repository"]["full_name"] == REPO, "Untrusted run or retry. Reconcile in SignPath.")
    return run


def prepare():
    state = configuration()
    tag = state["TAG"]
    run = original(tag)
    obj, sha = source(tag)
    require(str(run["id"]) == env["GITHUB_RUN_ID"] and run["head_sha"] == sha == env["GITHUB_SHA"]
            and obj == env["OBJECT"], "Source changed or duplicate submission")
    inputs = artifacts(run["id"])
    require(inputs.keys() == INPUTS, "Missing packages or previous signing attempt")
    root = Path("bundle")
    root.mkdir()
    shutil.copyfile("web/www/public/install.ps1", root / "install.ps1")
    for arch in ["amd64", "arm64"]:
        for p in Path("inputs/release-windows-" + arch).iterdir():
            require(not (root / p.name).exists(), "Duplicate package")
            shutil.copyfile(p, root / p.name)
    state.update(run=run["id"], sha=sha, object=obj, inputs=inputs, unsigned=manifest(root, tag))
    Path("prepared.json").write_text(json.dumps(state))
    output("version", version(tag))


def api(state, suffix=""):
    rid = str(UUID(state["request"]))
    url = f"https://app.signpath.io/Api/v1/{state['ORG']}/SigningRequests/{rid}"
    req = urllib.request.Request(url + suffix, headers={"Authorization": "Bearer " + env["API_TOKEN"]})
    # Never forward credentials to a redirected host.
    opener = urllib.request.build_opener(NoRedirect)
    with opener.open(req, timeout=90 if suffix else 10) as resp:
        if suffix:
            return resp.read()
        data = json.load(resp)
    require(data["projectSlug"] == state["PROJECT"] and data["signingPolicySlug"] == state["POLICY"]
            and data["artifactConfigurationSlug"] == state["CONFIG"]
            and data["unsignedArtifactLink"].lower() == (url + "/UnsignedArtifact").lower()
            and data["parameters"]["version"] == version(state["TAG"]), "Request identity mismatch")
    return data


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def check_origin(state, data):
    origin = data["origin"]
    repo = origin["repositoryData"]
    run = f"{URL}/actions/runs/{state['run']}"
    require(repo["url"].removesuffix(".git") == URL and repo["commitId"] == state["sha"]
            and origin["buildData"]["url"] in (run, run + "/job/" + str(state["job"])),
            "SignPath did not verify the expected GitHub source and build")


def status(data):
    value = data["status"]
    require(value in PENDING | {"Completed"} and data["isFinalStatus"] == (value == "Completed"),
            f"Signing blocked: {value}, {data.get('workflowStatus')}")
    return value


def poll(state, read, alert, deadline, clock=time.monotonic, sleep=time.sleep):
    while True:
        try:
            current = status(read(state))
        except urllib.error.HTTPError as exc:
            if exc.code != 429:
                raise
            delay = max(10, int(exc.headers.get("Retry-After", "30")))
            require(clock() + delay < deadline, "Rate limited at deadline. Check request manually")
            sleep(delay)
            continue
        state["last"] = current
        if current == "Completed":
            return "ready"
        if current == "WaitingForApproval" and "notification" not in state:
            state["notification"] = "failed or unknown"
            try:
                state["notification"] = alert(state)
            except Exception:
                summary("::error::Pushover delivery failed or unknown. Check SignPath email. No retry.")
        remaining = deadline - clock()
        if remaining <= 0:
            return "deferred"
        sleep(min(15, remaining))


def alert(state):
    run = f"{URL}/actions/runs/{state['run']}"
    return notify.send(f"ascii-chat {state['TAG']}: approve Windows signing",
                       f"{state['TAG']} {state['sha'][:10]} amd64 + arm64 {state['request']} {run}",
                       state["portal"])


def watch():
    start, submitted = time.monotonic(), time.time()
    state = json.loads(Path("prepared.json").read_text())
    rid = str(UUID(env["REQUEST"]))
    portal = env["PORTAL"]
    require(portal.lower() == f"https://app.signpath.io/web/{state['ORG']}/signingrequests/{rid}".lower(),
            "Unexpected SignPath portal")
    jobs = gh(f"actions/runs/{state['run']}/jobs?per_page=100")["jobs"]
    job = unique(j for j in jobs if j["name"] == env["GITHUB_JOB"])
    state.update(job=job["id"], request=rid, portal=portal, submitted=submitted,
                 deadline=submitted + WINDOW, artifact=[int(env["ARTIFACT"]), "sha256:" + env["DIGEST"]])
    summary(f"Signing request [{rid}]({portal})")
    state["result"] = poll(state, api, alert, start + WINDOW)
    if state["result"] == "deferred":
        check_origin(state, api(state))
        summary(f"Deferred ({state['last']}). Unpublished. Run complete-release.yml after completion.")
    state["checked"] = time.time()
    Path("record.json").write_text(json.dumps(state, sort_keys=True, indent=2))
    output("ready", str(state["result"] == "ready").lower())


def eligible(state, resume, now):
    if resume:
        require(state["result"] == "deferred" and state["last"] in PENDING
                and state["submitted"] + WINDOW == state["deadline"] <= state["checked"] <= now,
                "Only a verified timeout can be resumed")
    else:
        require(state["result"] == "ready" and state["last"] == "Completed", "No automatic completion")


def retrieve():
    config = configuration()
    tag = config["TAG"]
    run = original(tag)
    resume = env["GITHUB_EVENT_NAME"] == "workflow_dispatch"
    require((resume and env["GITHUB_REF"] == "refs/heads/master" and run["conclusion"] == "success")
            or (not resume and str(run["id"]) == env["GITHUB_RUN_ID"] and env["GITHUB_REF"] == "refs/tags/" + tag),
            "Wrong original run or untrusted ref")
    items = artifacts(run["id"])
    require(items.keys() == INPUTS | {"unsigned-windows", "signing-record"},
            "Missing or expired checkpoint or original build. Do not rebuild")
    with fetch(items.pop("signing-record")) as record:
        state = json.loads(record.read("record.json"))
    require(all(state[k] == v for k, v in config.items()) and state["run"] == run["id"]
            and source(tag) == (state["object"], state["sha"]) and state["sha"] == run["head_sha"]
            and state["artifact"] == items.pop("unsigned-windows") and state["inputs"] == items,
            "Tag, configuration, origin or input changed")
    eligible(state, resume, time.time())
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
        summary(f"Still {data['status']}. Check {state['portal']} and retry after completion.")
        return
    unsigned = api(state, "/UnsignedArtifact")
    require("sha256:" + sha256(unsigned).hexdigest() == state["artifact"][1], "SignPath input mismatch")
    root = Path("release-assets")
    root.mkdir()
    with ZipFile(BytesIO(api(state, "/SignedArtifact"))) as signed:
        for name in members(signed):
            require("/" not in name, "Unexpected signed path")
            (root / name).write_bytes(signed.read(name))
    final = manifest(root, tag)
    require(final.keys() == state["unsigned"].keys(), "Package paths changed")
    for name, digest in final.items():
        if name.endswith((".exe", ".dll", ".ps1", ".msi", ".zip")):
            require(digest != state["unsigned"][name], f"Unchanged signing target {name}")
            print(digest, name)
        else:
            require(digest == state["unsigned"][name], f"Changed unsigned member {name}")
    for name in sorted(INPUTS):
        if name.startswith("release-windows-") or name == "release-man1":
            continue
        with fetch(items[name]) as archive:
            paths = list(members(archive))
            require(paths, f"Empty {name}")
            for path in paths:
                require("/" not in path and not (root / path).exists() and "-Windows-" not in path
                        and path.endswith((".sh", ".asc", ".rpm", ".deb", ".tar.gz", ".pkg")),
                        f"Invalid asset {path}")
                (root / path).write_bytes(archive.read(path))
    output("sha", state["sha"])
    output("ready", "true")


if __name__ == "__main__":
    {"prepare": prepare, "watch": watch, "retrieve": retrieve}[sys.argv[1]]()
