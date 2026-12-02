// @live-editor interactive
/**
 * The Save Content prompt as a form: its answers, its table and a press that
 * sets rows first.
 *
 * Its column headings (Asset, File, Type) are buttons in Slate, because a
 * sortable heading is an SButton, and they used to be reported among the
 * dialog's buttons, so a client offered "Asset" as an answer. Its rows are the
 * real input: which packages Save Selected writes.
 *
 * Raised the way the editor's own Save All raises it, from a Slate tick, over
 * two saved materials made dirty here. One row is unticked through `set`, Save
 * Selected is pressed, and the files on disk say which one was written. An
 * interactive editor, because the save prompt cancels itself under
 * -unattended.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { LiveServer, resultJson } from "./server.js";
import { closeLiveBridges, liveBridge, liveTarget } from "./harness.js";
import { readEngineSnapshot } from "../../src/editor/engine-observer.js";

const target = await liveTarget();
let server: LiveServer;

const DIR = "/Game/MCPTest/DialogForm";
const KEEP = "M_DialogFormSaved";
const SKIP = "M_DialogFormUnticked";

beforeAll(async () => {
  // auto, so the presses below are the test's own and no form is raised.
  server = await LiveServer.start({
    projects: [target.uproject],
    env: { UE_MCP_DIALOG_MODE: "auto" },
  });
}, 240_000);

afterAll(async () => {
  try {
    if ((await listDialogs()).length > 0) await server.call("editor", { action: "respond_to_dialog", buttonLabel: "Cancel" });
    await server.call("editor", { action: "discard_dirty", packages: [`${DIR}/${KEEP}`, `${DIR}/${SKIP}`], allowContent: true });
    await (await liveBridge()).call("delete_folder", { path: DIR, force: true }, 60_000);
  } finally {
    await server?.close();
    closeLiveBridges();
  }
});

async function listDialogs(): Promise<any[]> {
  const listed = resultJson<any>(await server.call("editor", { action: "list_dialogs" }));
  return Array.isArray(listed.dialogs) ? listed.dialogs : [];
}

/** Setup the engine offers no action for, sent to the bridge directly: the server gates execute_python behind a task summary. */
async function python(code: string): Promise<void> {
  const bridge = await liveBridge();
  const r = (await bridge.call("execute_python", { code }, 60_000)) as { success?: boolean };
  expect(r.success, JSON.stringify(r)).toBe(true);
}

function uassetOf(name: string): string {
  return path.join(target.projectDir, "Content", "MCPTest", "DialogForm", `${name}.uasset`);
}

function rowFor(form: any, name: string): any {
  return form.tables.flatMap((t: any) => t.rows).find((r: any) => r.cells[0] === name);
}

/** The prompt, once its rows for both materials are generated: the list fills a frame after the window opens. */
async function waitForSavePrompt(): Promise<any> {
  const deadline = Date.now() + 30_000;
  for (;;) {
    const [dialog] = await listDialogs();
    if (dialog?.form && rowFor(dialog.form, KEEP) && rowFor(dialog.form, SKIP)) return dialog;
    if (Date.now() > deadline) throw new Error(`no Save Content prompt with both rows: ${JSON.stringify(dialog)}`);
    await new Promise((r) => setTimeout(r, 250));
  }
}

describe("the Save Content prompt as a form", () => {
  it("reports only its answers as buttons, its rows as a table, and saves only the rows left ticked", async () => {
    expect(await listDialogs()).toHaveLength(0);

    // Two materials on disk, then both dirty in memory.
    for (const name of [KEEP, SKIP]) {
      const created = await server.call("material", { action: "create", name, packagePath: DIR });
      expect(created.isError, created.text).toBe(false);
    }
    for (const name of [KEEP, SKIP]) {
      const saved = await server.call("asset", { action: "save", assetPath: `${DIR}/${name}`, force: true });
      expect(saved.isError, saved.text).toBe(false);
    }
    for (const name of [KEEP, SKIP]) {
      const written = await server.call("editor", { action: "set_property", objectPath: `${DIR}/${name}`, propertyName: "TwoSided", value: true, save: false });
      expect(written.isError, written.text).toBe(false);
    }
    const before = { keep: fs.statSync(uassetOf(KEEP)).mtimeMs, skip: fs.statSync(uassetOf(SKIP)).mtimeMs };
    const dirty = resultJson<any>(await server.call("editor", { action: "list_dirty_packages" }));
    expect(JSON.stringify(dirty)).toContain(`${DIR}/${KEEP}`);
    expect(JSON.stringify(dirty)).toContain(`${DIR}/${SKIP}`);

    // Save All with its prompt, raised on the next Slate tick so this call returns first.
    await python([
      "import unreal",
      "state = {}",
      "def fire(dt):",
      "    unreal.unregister_slate_post_tick_callback(state['h'])",
      "    unreal.EditorLoadingAndSavingUtils.save_dirty_packages_with_dialog(False, True)",
      "state['h'] = unreal.register_slate_post_tick_callback(fire)",
    ].join("\n"));

    let pressed = false;
    try {
      const dialog = await waitForSavePrompt();
      expect(dialog.title).toBe("Save Content");

      // The answers and nothing else: no column heading, no row.
      expect(dialog.buttons).toEqual(["Save Selected", "Don't Save", "Cancel"]);
      expect(dialog.choices.map((c: any) => c.buttonLabel)).toEqual(dialog.buttons);

      // The package list as a table: its headings, and a ticked row per material.
      const tables: any[] = dialog.form.tables;
      expect(tables, JSON.stringify(dialog.form)).toHaveLength(1);
      expect(tables[0].columns).toEqual(["Asset", "File", "Type"]);
      const keep = rowFor(dialog.form, KEEP);
      const skip = rowFor(dialog.form, SKIP);
      expect(keep.cells).toEqual([KEEP, `${DIR}/${KEEP}`, "/Script/Engine.Material"]);
      expect(keep.id).toBe(keep.cells.join(" | "));
      expect(keep.checked).toBe(true);
      expect(skip.checked).toBe(true);
      // The header's select-all box is the table's, not a checkbox of the dialog.
      expect(dialog.form.checkboxes).toEqual([]);

      // The status file carries the same form, for a reader that cannot call the editor.
      const snapshotDeadline = Date.now() + 10_000;
      let snapshotRow: any;
      while (!snapshotRow && Date.now() < snapshotDeadline) {
        const modal: any = readEngineSnapshot(target.uproject)?.modal;
        snapshotRow = modal?.form ? rowFor(modal.form, KEEP) : undefined;
        if (!snapshotRow) await new Promise((r) => setTimeout(r, 250));
        else expect(modal.buttons).toEqual(dialog.buttons);
      }
      expect(snapshotRow?.id).toBe(keep.id);

      // A heading is not an answer.
      const heading = resultJson<any>(await server.call("editor", { action: "respond_to_dialog", buttonLabel: "Asset" }));
      expect(heading.success, JSON.stringify(heading)).toBe(false);
      expect(heading.clickedButton).toBeUndefined();
      expect(heading.availableButtons).toEqual(dialog.buttons);
      expect((await listDialogs())[0]?.title).toBe("Save Content");

      // A row the dialog does not have refuses the press and lists the rows it has.
      const stale = await server.call("editor", {
        action: "respond_to_dialog",
        buttonLabel: "Save Selected",
        set: [{ row: "M_NoSuchRow | /Game/Nowhere | /Script/Engine.Material", checked: false }],
      });
      expect(stale.text).toContain("no longer has");
      expect(stale.text).toContain(keep.id);
      expect(stale.text).not.toContain("clickedButton");
      expect(rowFor((await listDialogs())[0].form, KEEP).checked).toBe(true);

      // Untick every row but one, then Save Selected, in one call.
      const untick = dialog.form.tables[0].rows
        .filter((r: any) => r.id !== keep.id && r.checked === true)
        .map((r: any) => ({ row: r.id, checked: false }));
      expect(untick).toContainEqual({ row: skip.id, checked: false });
      const response = await server.call("editor", { action: "respond_to_dialog", buttonLabel: "Save Selected", set: untick });
      expect(response.isError, response.text).toBe(false);
      pressed = true;
      const body = resultJson<any>(response);
      expect(body.clickedButton).toBe("Save Selected");
      expect(body.setApplied).toContainEqual({ row: skip.id, requested: false, previous: true, checked: false });
    } finally {
      if (!pressed && (await listDialogs()).length > 0) {
        await server.call("editor", { action: "respond_to_dialog", buttonLabel: "Cancel" });
      }
    }

    // What the press actually wrote: the ticked material, and not the other.
    const deadline = Date.now() + 30_000;
    while ((await listDialogs()).length > 0 && Date.now() < deadline) await new Promise((r) => setTimeout(r, 250));
    const after = resultJson<any>(await server.call("editor", { action: "list_dirty_packages" }));
    expect(JSON.stringify(after)).not.toContain(`${DIR}/${KEEP}`);
    expect(JSON.stringify(after)).toContain(`${DIR}/${SKIP}`);
    expect(fs.statSync(uassetOf(KEEP)).mtimeMs).toBeGreaterThan(before.keep);
    expect(fs.statSync(uassetOf(SKIP)).mtimeMs).toBe(before.skip);
  }, 240_000);
});
