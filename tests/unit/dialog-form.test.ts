/**
 * A dialog's input as one form: tables with row ids, checkboxes, text fields
 * and combos, carried from list_dialogs and the status file to every consumer,
 * and answered with `set` in the same call as the press.
 */
import { afterEach, describe, expect, it, vi } from "vitest";
import { DialogGuard, onDialogEvent, type DialogEvent, type GuardDeps } from "../../src/editor/dialog-guard.js";
import type { DialogForm, DialogPromptRequest } from "../../src/contract/daemon.js";

const BUTTONS = ["Save Selected", "Don't Save", "Cancel"];
const CHOICES = BUTTONS.map((b) => ({ buttonLabel: b, respondWith: `editor(respond_to_dialog, buttonLabel="${b}")` }));
const ROW = ["M_Rock", "/Game/Mat/M_Rock", "/Script/Engine.Material"];
const FORM: DialogForm = {
  tables: [{
    columns: ["Asset", "File", "Type"],
    rows: [{ id: ROW.join(" | "), cells: ROW, checked: true, enabled: true }],
  }],
  checkboxes: [],
  textFields: [],
  combos: [{ index: 0, label: "Import As", value: "DataTable", enabled: true, optionsReadable: true, options: ["DataTable", "CurveTable"] }],
};
const listed = (form: DialogForm = FORM) => ({
  dialogs: [{ title: "Save Content", message: "Select Content to Save", buttons: BUTTONS, choices: CHOICES, form }],
});

const saved = { ...process.env };
afterEach(() => {
  for (const k of Object.keys(process.env)) if (!(k in saved)) delete process.env[k];
  Object.assign(process.env, saved);
});

function make(over: Partial<GuardDeps> = {}) {
  const guard = new DialogGuard({
    mode: over.mode ?? (() => "auto"),
    probe: over.probe ?? (async () => listed()),
    press: over.press ?? (async () => ({ success: true, answered: true })),
    prompt: over.prompt,
  });
  guard.label = "Scratch";
  return guard;
}

describe("the form reaches every consumer", () => {
  it("is read from list_dialogs and handed to an extension's prompt", async () => {
    process.env.UE_MCP_ELICIT_MIN_HUMAN_MS = "0";
    const prompt = vi.fn(async (_req: DialogPromptRequest) => ({ action: "accept" as const, content: { button: "Cancel" } }));
    const guard = make({ mode: () => "interactive", prompt: () => prompt });
    await guard.check("editor.stop_editor", "action");
    expect(prompt.mock.calls[0][0].dialog.form).toEqual(FORM);
  });

  it("is on the dialog events", async () => {
    const seen: DialogEvent[] = [];
    const off = onDialogEvent((e) => seen.push(e));
    try {
      await make().check("project.get_status", "action");
    } finally {
      off();
    }
    expect(seen.find((e) => e.type === "opened")?.form).toEqual(FORM);
  });

  it("keeps a combo's options when the status file reports the form without them", async () => {
    const seen: DialogEvent[] = [];
    const guard = make();
    await guard.check("project.get_status", "action");
    const off = onDialogEvent((e) => seen.push(e));
    try {
      const fromStatus = { ...FORM, combos: [{ index: 0, label: "Import As", value: "DataTable", enabled: true }] };
      guard.note({ title: "Save Content", message: "Select Content to Save", buttons: BUTTONS, choices: [], form: fromStatus });
    } finally {
      off();
    }
    expect(guard.current?.form?.combos[0].options).toEqual(["DataTable", "CurveTable"]);
    // Nothing a person can see changed, so nothing is announced.
    expect(seen.filter((e) => e.type === "updated")).toEqual([]);
  });

  it("announces a changed tick", async () => {
    const seen: DialogEvent[] = [];
    const guard = make();
    await guard.check("project.get_status", "action");
    const off = onDialogEvent((e) => seen.push(e));
    try {
      const unticked: DialogForm = { ...FORM, tables: [{ ...FORM.tables[0], rows: [{ ...FORM.tables[0].rows[0], checked: false }] }] };
      guard.note({ title: "Save Content", message: "Select Content to Save", buttons: BUTTONS, choices: [], form: unticked });
    } finally {
      off();
    }
    expect(seen.find((e) => e.type === "updated")?.form?.tables[0].rows[0].checked).toBe(false);
  });
});

describe("answering with the form", () => {
  it("sends an extension's content.set with the button, in one press", async () => {
    process.env.UE_MCP_ELICIT_MIN_HUMAN_MS = "0";
    const press = vi.fn(async () => ({ success: true, answered: true }));
    const set = [{ row: ROW.join(" | "), checked: false }];
    const prompt = vi.fn(async () => ({ action: "accept" as const, content: { button: "Save Selected", set } as never }));
    const guard = make({ mode: () => "interactive", press, prompt: () => prompt });
    await guard.check("editor.stop_editor", "action");
    expect(press).toHaveBeenCalledWith("Save Selected", undefined, set);
  });

  it("ignores a malformed content.set rather than pressing with it", async () => {
    process.env.UE_MCP_ELICIT_MIN_HUMAN_MS = "0";
    const press = vi.fn(async () => ({ success: true, answered: true }));
    const prompt = vi.fn(async () => ({ action: "accept" as const, content: { button: "Save Selected", set: [{ row: 3 }] } as never }));
    const guard = make({ mode: () => "interactive", press, prompt: () => prompt });
    await guard.check("editor.stop_editor", "action");
    expect(press).toHaveBeenCalledWith("Save Selected");
  });
});
