// @live-editor headless
/**
 * replace_widget_class (#2222): a Button in a list swapped for a Border keeps
 * its name, place among its siblings, child and shared properties; the dry run
 * reports what would be copied and lost first.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/WidgetReplace";
const WBP = `${DIR}/WBP_ReplaceClass`;

type Json = Record<string, any>;
type TreeNode = { name: string; class: string; children?: TreeNode[] };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

function find(node: TreeNode, name: string): TreeNode | undefined {
  if (node.name === name) return node;
  for (const child of node.children ?? []) {
    const hit = find(child, name);
    if (hit) return hit;
  }
  return undefined;
}

async function tree(): Promise<TreeNode> {
  return (await call("read_widget_tree", { assetPath: WBP })).widgetTree as TreeNode;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_asset", { assetPath: WBP, force: true });
  await call("create_widget_blueprint", { assetPath: WBP });
  await call("add_widget", { assetPath: WBP, widgetClass: "CanvasPanel", widgetName: "Root" });
  await call("add_widget", { assetPath: WBP, widgetClass: "VerticalBox", widgetName: "List", parentWidgetName: "Root" });
  await call("add_widget", { assetPath: WBP, widgetClass: "TextBlock", widgetName: "Label", parentWidgetName: "List" });
  await call("add_widget", { assetPath: WBP, widgetClass: "Button", widgetName: "Btn", parentWidgetName: "List" });
  await call("add_widget", { assetPath: WBP, widgetClass: "TextBlock", widgetName: "BtnText", parentWidgetName: "Btn" });
  await call("add_widget", { assetPath: WBP, widgetClass: "Spacer", widgetName: "Gap", parentWidgetName: "List" });
  await call("set_widget_property", { assetPath: WBP, widgetName: "Btn", propertyName: "ToolTipText", value: "Press me" });
  await call("set_widget_property", { assetPath: WBP, widgetName: "Btn", propertyName: "ClickMethod", value: "PreciseClick" });
  await call("set_widget_property", { assetPath: WBP, widgetName: "BtnText", propertyName: "Text", value: "Start" });
}, 120_000);

afterAll(async () => {
  if (!bridge) return;
  await callBridge(bridge, "delete_asset", { assetPath: WBP, force: true });
  disconnectBridge();
});

describe("replace_widget_class", () => {
  it("previews, then swaps a Button for a Border in place keeping name, order, child and shared properties", async () => {
    const preview = await call("replace_widget_class", { assetPath: WBP, widgetName: "Btn", newClass: "Border", dryRun: true });
    expect(preview.dryRun).toBe(true);
    expect(preview.sharedClass).toBe("ContentWidget");
    expect(preview.copiedProperties).toContain("ToolTipText");
    expect(preview.lostProperties).toContain("ClickMethod");
    expect(preview.childrenMoved).toBe(1);
    expect(find(await tree(), "Btn")?.class).toBe("Button");

    const refused = await callBridge(bridge, "replace_widget_class", { assetPath: WBP, widgetName: "List", newClass: "Border" });
    expect(succeeded(refused)).toBe(false);

    const swapped = await call("replace_widget_class", { assetPath: WBP, widgetName: "Btn", newClass: "Border" });
    expect(swapped.updated).toBe(true);
    expect(swapped.compiled).toBe(true);
    expect(swapped.saved).toBe(false);

    const t = await tree();
    const list = find(t, "List")!;
    expect((list.children ?? []).map((c) => c.name)).toEqual(["Label", "Btn", "Gap"]);
    const btn = find(t, "Btn")!;
    expect(btn.class).toBe("Border");
    expect((btn.children ?? []).map((c) => c.name)).toEqual(["BtnText"]);

    const props = (await call("get_widget_properties", { assetPath: WBP, widgetName: "Btn" })).widget.properties as Record<string, string>;
    expect(JSON.stringify(props.ToolTipText)).toContain("Press me");
    const text = (await call("get_widget_properties", { assetPath: WBP, widgetName: "BtnText" })).widget.properties as Record<string, string>;
    expect(JSON.stringify(text.Text)).toContain("Start");

    const again = await call("replace_widget_class", { assetPath: WBP, widgetName: "Btn", newClass: "Border" });
    expect(again.unchanged).toBe(true);

    // The inverse swaps back to Button; ClickMethod only the Button had is not carried back.
    const rollback = swapped.rollback as { method: string; payload: Json };
    expect(rollback.method).toBe("replace_widget_class");
    expect(swapped.rollbackLossy).toBe(true);
    await call(rollback.method, rollback.payload);
    const back = find(await tree(), "Btn")!;
    expect(back.class).toBe("Button");
    expect((back.children ?? []).map((c) => c.name)).toEqual(["BtnText"]);
    const backProps = (await call("get_widget_properties", { assetPath: WBP, widgetName: "Btn" })).widget.properties as Record<string, string>;
    expect(JSON.stringify(backProps.ToolTipText)).toContain("Press me");
  }, 120_000);
});
