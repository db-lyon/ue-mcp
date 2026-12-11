// @session independent: Pure ini utility over whatever directory it is handed.
import * as fs from "node:fs";
import * as path from "node:path";
import { resolveInside } from "../core/path-guard.js";

/**
 * Resolve a config file name to an absolute path, preferring DefaultEngine.ini-style
 * names. The result is always inside configDir; anything else throws.
 */
export function resolveConfigPath(configDir: string, configName: string): string {
  if (typeof configName !== "string" || configName === "") throw new Error("Missing 'configName'");
  if (path.isAbsolute(configName)) return resolveInside([configDir], configName);
  if (!configName.endsWith(".ini")) configName += ".ini";
  if (!configName.startsWith("Default")) {
    const defaultPath = resolveInside([configDir], `Default${configName}`);
    if (fs.existsSync(defaultPath)) return defaultPath;
  }
  return resolveInside([configDir], configName);
}

/** Recursively collect every .ini file under `dir`. */
export function findIniFiles(dir: string): string[] {
  const results: string[] = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) results.push(...findIniFiles(full));
    else if (entry.name.endsWith(".ini")) results.push(full);
  }
  return results;
}

/** Minimal INI parser. Strips the leading +/-/. modifiers UE uses for array
 *  merge syntax. Lines outside any section land under "Global". Every object
 *  has a null prototype, so a section or key named __proto__ is plain data. */
export function parseIni(content: string): Record<string, Record<string, string>> {
  const sections: Record<string, Record<string, string>> = Object.create(null);
  let current = "Global";
  for (const line of content.split(/\r?\n/)) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith(";") || trimmed.startsWith("#")) continue;
    if (trimmed.startsWith("[") && trimmed.endsWith("]")) {
      current = trimmed.slice(1, -1);
      if (!sections[current]) sections[current] = Object.create(null);
      continue;
    }
    if (!sections[current]) sections[current] = Object.create(null);
    const eq = trimmed.indexOf("=");
    if (eq > 0) {
      const key = trimmed.slice(0, eq).replace(/^[+\-.]/, "");
      sections[current][key] = trimmed.slice(eq + 1);
    }
  }
  return sections;
}

/** One line of an array key: its operator (`+`, `-`, `.`, `!`, or `""` for none) and value. */
export interface IniArrayEntry {
  op: string;
  value: string;
}

/** An ini file read with its array keys kept whole. */
export interface IniDocument {
  /** Every key's value; an array key (repeated, or written with an operator) as every value in file order. */
  sections: Record<string, Record<string, string | string[]>>;
  /** For each array key, its lines with their operators, so removals and clears stay visible. */
  arrayEntries: Record<string, Record<string, IniArrayEntry[]>>;
}

/**
 * INI parser that keeps array keys (#1819). Unreal writes an array as repeated
 * `+Key=` lines (and `-`, `.`, `!` to remove, add duplicates, or clear), and
 * parseIni keeps only the last of them, so a file of 50 gameplay tags read as
 * one. A key written once with no operator stays a plain string.
 */
export function parseIniDocument(content: string): IniDocument {
  const lines: Record<string, Record<string, IniArrayEntry[]>> = Object.create(null);
  let current = "Global";
  for (const line of content.replace(/^﻿/, "").split(/\r?\n/)) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith(";") || trimmed.startsWith("#")) continue;
    if (trimmed.startsWith("[") && trimmed.endsWith("]")) {
      current = trimmed.slice(1, -1);
      if (!lines[current]) lines[current] = Object.create(null);
      continue;
    }
    if (!lines[current]) lines[current] = Object.create(null);
    const eq = trimmed.indexOf("=");
    // `!Key` clears an array and may carry no `=`.
    const head = eq > 0 ? trimmed.slice(0, eq) : trimmed.startsWith("!") ? trimmed : "";
    if (!head) continue;
    const op = /^[+\-.!]/.test(head) ? head[0] : "";
    const key = op ? head.slice(1) : head;
    if (!key) continue;
    (lines[current][key] ??= []).push({ op, value: eq > 0 ? trimmed.slice(eq + 1) : "" });
  }

  const sections: IniDocument["sections"] = Object.create(null);
  const arrayEntries: IniDocument["arrayEntries"] = Object.create(null);
  for (const [section, keys] of Object.entries(lines)) {
    sections[section] = Object.create(null);
    for (const [key, entries] of Object.entries(keys)) {
      const isArray = entries.length > 1 || entries.some((e) => e.op !== "");
      if (!isArray) {
        sections[section][key] = entries[0].value;
        continue;
      }
      // This file's operations applied in order: `!` clears, `-` removes, `+` adds once, `.` and none add.
      let values: string[] = [];
      for (const e of entries) {
        if (e.op === "!") values = [];
        else if (e.op === "-") values = values.filter((v) => v !== e.value);
        else if (e.op === "+") { if (!values.includes(e.value)) values.push(e.value); }
        else values.push(e.value);
      }
      sections[section][key] = values;
      (arrayEntries[section] ??= Object.create(null))[key] = entries;
    }
  }
  return { sections, arrayEntries };
}

/** Group dotted gameplay-tag identifiers into a nested tree of null-prototype objects. */
export function buildTagTree(tags: string[]): Record<string, unknown> {
  const tree: Record<string, unknown> = Object.create(null);
  for (const tag of tags) {
    let current = tree;
    for (const part of tag.split(".")) {
      if (!current[part]) current[part] = Object.create(null);
      current = current[part] as Record<string, unknown>;
    }
  }
  return tree;
}
