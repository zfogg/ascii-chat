import { afterEach, expect, test, vi } from "vite-plus/test";
import type { CaptionReply, CaptionRequest } from "../../src/captions/caption.worker";
import { CaptionSession } from "../../src/captions/CaptionSession";

afterEach(() => vi.unstubAllGlobals());

test("an audio backlog reset preserves confirmed text until an explicit restart", () => {
  const sent: CaptionRequest[] = [];
  class MockWorker {
    onmessage?: ({ data }: { data: CaptionReply }) => void;
    postMessage(message: CaptionRequest) {
      sent.push(message);
    }
    terminate() {}
  }

  const worker = new MockWorker();
  vi.stubGlobal(
    "Worker",
    vi.fn(function() {
      return worker;
    }),
  );
  const publish = vi.fn();
  const session = new CaptionSession("/wasm/caption-web.mjs", "en", { text: publish, ready: vi.fn(), error: vi.fn() });
  const reply = (data: CaptionReply) => worker.onmessage?.({ data });
  const feed = (size: number) => session.push(new Float32Array(size), 1, 16_000);

  reply({ type: "ready" });
  feed(320);
  reply({ type: "processed", epoch: 1, text: " a quick brown fox" });
  feed(320);
  feed(33_000);
  reply({ type: "processed", epoch: 1, text: "a quick brown fox jumps" });
  expect(sent.at(-1)).toMatchObject({ type: "audio", epoch: 1, reset: true });
  reply({ type: "processed", epoch: 1, text: "" });
  expect(publish.mock.calls).toEqual([["a quick brown fox"], ["a quick brown fox jumps"]]);

  feed(320);
  reply({ type: "processed", epoch: 1, text: " over the lazy dog." });
  feed(320);
  reply({ type: "processed", epoch: 1, text: " over the lazy dog. The weather is clear." });
  expect(publish).toHaveBeenLastCalledWith("a quick brown fox jumps over the lazy dog. The weather is clear.");

  feed(320);
  session.restart();
  expect(publish).toHaveBeenLastCalledWith("");
  reply({ type: "processed", epoch: 1, text: "obsolete after seek" });
  expect(publish).toHaveBeenLastCalledWith("");
  feed(320);
  reply({ type: "processed", epoch: 2, text: " ready again" });
  expect(publish).toHaveBeenLastCalledWith("ready again");
  session.close();
});
