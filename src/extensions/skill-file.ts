// @session independent: The SKILL.md format and where skill folders sit; text and path rules, plus the skills.dir key of the project directory it is handed.
/**
 * What a skill is on disk, said once: a folder holding a SKILL.md whose YAML
 * frontmatter carries `name` and `description`, shipped under a package's
 * `skills/` and installed into a project's `.claude/skills/`. Installing,
 * listing, checking and serving skills all read and write SKILL.md through
 * this module.
 */
import * as path from "node:path";
import yaml from "js-yaml";
import { localConfigPath, projectConfigPath, readUeMcpBlock } from "../config/ue-mcp-config.js";
import { warn } from "../core/log.js";

/** A package's skills folder, relative to its root: ue-mcp's own and every plugin's. */
export const PACKAGE_SKILLS_DIR = "skills";

/** Where a project's installed skills live, relative to the project. */
export const PROJECT_SKILLS_DIR = ".claude/skills";

/** The skills folder of the package rooted at `pkgDir`. */
export function pluginSkillsRoot(pkgDir: string): string {
  return path.join(pkgDir, PACKAGE_SKILLS_DIR);
}

/**
 * The folder a project installs its skills into, relative to the project and
 * with forward slashes: `skills.dir` in the `ue-mcp:` block of
 * ue-mcp.local.yml or ue-mcp.yml (the local file wins), else
 * PROJECT_SKILLS_DIR (#2056). `.agents/skills` is the usual alternative, the
 * Agent Skills folder other agents read. A value that is absolute or leaves
 * the project is warned about and ignored.
 */
export function projectSkillsDir(projectDir: string): string {
  for (const file of [localConfigPath(projectDir), projectConfigPath(projectDir)]) {
    const skills = readUeMcpBlock(file).skills;
    const dir = skills && typeof skills === "object" ? (skills as { dir?: unknown }).dir : undefined;
    if (typeof dir !== "string" || dir.trim() === "") continue;
    const rel = path.posix.normalize(dir.trim().replace(/\\/g, "/")).replace(/\/+$/, "");
    if (path.isAbsolute(dir.trim()) || path.posix.isAbsolute(rel) || rel === "." || rel === ".." || rel.startsWith("../")) {
      warn("skills", `skills.dir '${dir}' in ${file} must be a folder inside the project, such as .agents/skills; installing into ${PROJECT_SKILLS_DIR} instead.`);
      return PROJECT_SKILLS_DIR;
    }
    return rel;
  }
  return PROJECT_SKILLS_DIR;
}

/** Where installed skills live for a project. */
export function projectSkillsRoot(projectDir: string): string {
  return path.join(projectDir, ...projectSkillsDir(projectDir).split("/"));
}

const FRONTMATTER = /^---\r?\n([\s\S]*?)\r?\n---[ \t]*(?:\r?\n|$)/;

/** Split SKILL.md into its frontmatter and body without ever throwing. */
export function parseSkillFile(text: string): { frontmatter: Record<string, unknown>; body: string; problems: string[] } {
  const m = FRONTMATTER.exec(text);
  if (!m) return { frontmatter: {}, body: text, problems: ["SKILL.md has no frontmatter block."] };
  const body = text.slice(m[0].length).replace(/^(?:[ \t]*\r?\n)+/, "");
  try {
    const doc = yaml.load(m[1]);
    if (doc === undefined || doc === null) return { frontmatter: {}, body, problems: ["SKILL.md frontmatter is empty."] };
    if (typeof doc !== "object" || Array.isArray(doc)) {
      return { frontmatter: {}, body, problems: ["SKILL.md frontmatter is not a mapping of keys to values."] };
    }
    return { frontmatter: doc as Record<string, unknown>, body, problems: [] };
  } catch (e) {
    const reason = e instanceof Error ? e.message.split("\n")[0] : String(e);
    return { frontmatter: {}, body, problems: [`SKILL.md frontmatter is not valid YAML: ${reason}`] };
  }
}

/** Set the frontmatter `name:`, adding the field or the whole block if missing. */
export function setFrontmatterName(text: string, name: string): string {
  const m = FRONTMATTER.exec(text);
  if (!m) return `---\nname: ${name}\n---\n\n${text}`;
  const line = /^name:[^\r\n]*$/m;
  const block = line.test(m[1]) ? m[1].replace(line, `name: ${name}`) : `name: ${name}\n${m[1]}`;
  const start = m.index + (m[0].startsWith("---\r\n") ? 5 : 4);
  return text.slice(0, start) + block + text.slice(start + m[1].length);
}
