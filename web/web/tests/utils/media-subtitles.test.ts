import { expect, test, vi } from "vite-plus/test";
import { extractMediaSubtitles, preferredSubtitle } from "../../src/utils/mediaSubtitles";

const probe = {
  streams: [
    {
      index: 2,
      codec_type: "subtitle",
      codec_name: "mov_text",
      tags: { language: "eng" },
      disposition: { default: 1 },
    },
    { index: 3, codec_type: "subtitle", codec_name: "subrip", tags: { language: "fre" } },
    { index: 4, codec_type: "subtitle", codec_name: "hdmv_pgs_subtitle", tags: { language: "deu" } },
  ],
};

const webvtt = "WEBVTT\n\n00:00.000 --> 00:01.000\nAuthored words";

test("the converter reads the default and browser-language subtitle tracks", async () => {
  const convert = vi.fn().mockResolvedValue(webvtt);
  const tracks = await extractMediaSubtitles(probe, "fr-CA", convert);
  expect(convert.mock.calls).toEqual([[2], [3]]);
  expect(preferredSubtitle(tracks, "auto")?.stream).toBe(2);
  expect(preferredSubtitle(tracks, "fr")?.stream).toBe(3);
  expect(preferredSubtitle(tracks, "de")).toBeUndefined();
});

test("a shared default and language track is read once, and an empty track allows recognition", async () => {
  const convert = vi.fn().mockResolvedValue("WEBVTT\n\n");
  expect(await extractMediaSubtitles(probe, "en", convert)).toEqual([]);
  expect(convert.mock.calls).toEqual([[2]]);
});
