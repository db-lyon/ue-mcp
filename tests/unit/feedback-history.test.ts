import { describe, expect, it } from "vitest";
import { similarPosted, titleSimilarity, type PostedFeedback } from "../../src/feedback/feedback-history.js";

const posted = (title: string, number: number): PostedFeedback => ({
  postedAt: "2026-12-01T00:00:00.000Z",
  title,
  repo: "db-lyon/ue-mcp",
  number,
  url: `https://github.com/db-lyon/ue-mcp/issues/${number}`,
  author: "bot",
  project: null,
});

describe("feedback history similarity (#1996)", () => {
  it("scores shared meaningful words and ignores filler", () => {
    expect(titleSimilarity("No native batch for console variables", "no native batch for console variables")).toBe(1);
    expect(titleSimilarity("the a of", "the a of")).toBe(0);
    expect(titleSimilarity("blueprint compile swallows the error text", "material graph loses a pin")).toBe(0);
  });

  it("names close titles, closest first, and leaves unrelated ones out", () => {
    const history = [
      posted("Skin-weight analysis by spatial region", 1),
      posted("Blueprint compile swallows the error text", 2),
      posted("Blueprint compile swallows the error message and line", 3),
    ];
    const found = similarPosted("blueprint compile swallows the error text", 0.5, history);
    expect(found.map((f) => f.number)).toEqual([2, 3]);
    expect(found[0].similarity).toBe(1);
  });
});
