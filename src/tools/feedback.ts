// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
import { z } from "zod";
import type { ToolDef, ToolContext } from "../surface/tool-types.js";
import { categoryTool } from "../surface/category-tool.js";
import { directive, isDirectiveResponse } from "../core/directive.js";
import { submitFeedback, type SubmitResult } from "../feedback/github-app.js";
import { readUserAuth } from "../github/auth.js";
import { getWorkarounds, clearWorkarounds, type WorkaroundScopeSource } from "./editor/workaround-tracker.js";
import { scrubSecrets } from "../feedback/secret-scrub.js";
import { privacyScrub } from "../feedback/privacy-scrub.js";
import { titleTooLong } from "../feedback/title-limit.js";
import { deferSubmission, deleteDeferred } from "../feedback/feedback-deferred.js";
import {
  writeFallbackReport,
  findByConfirmToken,
  deleteFallbackReport,
  type FallbackReport,
} from "../feedback/feedback-fallback.js";
import { FEEDBACK_MODE, type FeedbackMode } from "../config/modes.js";
import { clientAdvertisesElicitation } from "../editor/dialog-mode.js";
import { warn } from "../core/log.js";
import { routeFeedback, type RoutingDecision } from "../feedback/feedback-routing.js";
import { CORE_REPO, newIssueUrl, parseRepoSlug, repoSlug, sameRepo, type GitHubRepo } from "../github/repos.js";
import { readEnv } from "../core/env.js";
import { recordPosted, similarPosted } from "../feedback/feedback-history.js";

/**
 * The feedback mode for this session's project (config/modes.ts). The agent
 * has no surface to change it; the person running the server sets it with
 * `ue-mcp feedback mode`.
 */
function resolveFeedbackMode(ctx: ToolContext): FeedbackMode {
  return FEEDBACK_MODE.resolve(ctx.project?.projectDir ?? null).value ?? "interactive";
}

const PLACEHOLDER_TITLE_RE =
  /^(noop|nop|test|tests?|testing|x|y|z|todo|tbd|tba|ignore|ignored|stop|dummy|temp|tmp|placeholder|accidental|oops|cleanup|n\/?a|none|null|undefined|na|misc|\.+|-+)$/i;

const PLACEHOLDER_PHRASE_RE =
  /\b(ignore (previous|accidental|placeholder)|accidental (feedback|submission|tool call|placeholder)|placeholder feedback|stop accidental|cleanup needed|test submission)\b/i;

interface RejectionReason {
  code: string;
  message: string;
}

// Gate feedback on spam/placeholder shape ONLY. A python workaround is the
// common trigger but is NOT required: crashes, missing actions, and dead-end
// gaps are all legitimate reports with nothing to "work around". Requiring an
// executed python workaround (or a session-tracked execute_python call) before
// a report can be filed was suppressing exactly the reports that matter most
// (e.g. "this action crashed the editor"). pythonWorkaround and idealTool are
// optional enrichment; a substantive title + summary is enough to file.
//
// The trailing params are kept for signature/back-compat; they no longer gate.
export function validateSubmission(
  title: string,
  summary: string,
  _pythonWorkaround?: string | undefined,
  _idealTool?: string | undefined,
  _sessionWorkaroundCount?: number,
): RejectionReason | null {
  const t = (title ?? "").trim();
  const s = (summary ?? "").trim();

  if (t.length < 10) {
    return { code: "title_too_short", message: `Title must be at least 10 characters describing the specific tool gap (got ${t.length}).` };
  }
  const tooLong = titleTooLong(t);
  if (tooLong) return { code: "title_too_long", message: tooLong };
  if (PLACEHOLDER_TITLE_RE.test(t)) {
    return { code: "placeholder_title", message: `Title "${t}" is a placeholder. Titles must name a specific gap (e.g. "blueprint.set_class_default does not save asset").` };
  }
  if (PLACEHOLDER_PHRASE_RE.test(t) || PLACEHOLDER_PHRASE_RE.test(s)) {
    return { code: "meta_apology", message: `This looks like a meta/apology submission ("ignore previous", "accidental", etc). Do not file follow-ups about earlier accidental feedback.` };
  }
  if (s.length < 40) {
    return { code: "summary_too_short", message: `Summary must be at least 40 characters explaining what was attempted and why the native tool fell short (got ${s.length}).` };
  }
  if (s.toLowerCase() === t.toLowerCase()) {
    return { code: "summary_duplicates_title", message: `Summary must add information beyond the title.` };
  }
  return null;
}

/**
 * The words a category is recognised by in a report: its name, its label's
 * words and its label's keywords, matched at a word start (a short word as a
 * whole word). Null for a category that declares no keywords: its name alone
 * ("project", "editor") is too common a word to classify by.
 */
function categoryPattern(tool: ToolDef): RegExp | null {
  const label = tool.options?.label;
  if (!label?.keywords?.length) return null;
  const words = [
    tool.name.replace(/_/g, " "),
    ...(label.text?.split(/[^a-z0-9]+/i).filter((w) => w.length >= 3) ?? []),
    ...label.keywords,
  ].map((w) => w.trim().toLowerCase()).filter(Boolean);
  const alternatives = [...new Set(words)].map((w) => {
    const body = w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&").replace(/[\s_]+/g, ".?");
    return w.length <= 3 ? `${body}\\b` : body;
  });
  return new RegExp(`\\b(?:${alternatives.join("|")})`);
}

/** Labels that are not a category. */
const OTHER_LABELS: Array<[RegExp, string[]]> = [
  [/\binput.?action|input.?mapping|enhanced.?input|imc\b/, ["input", "gameplay"]],
  [/\bcrash|assert|exception/, ["bug"]],
];

/**
 * The tracker labels for a report: the category its ideal tool names, then
 * every category (of the graph handed in) whose name, label or keywords the
 * title or summary mentions.
 */
function inferLabels(title: string, summary: string, idealTool: string | undefined, categories: readonly ToolDef[]): string[] {
  const labels = new Set<string>(["agent-feedback"]);
  const names = new Set(categories.map((t) => t.name));

  // e.g. "blueprint(action=foo)" or "asset(action=bar)"
  const named = idealTool?.match(/^(\w+)\s*\(/)?.[1].toLowerCase();
  if (named && names.has(named)) labels.add(named);

  const text = `${title} ${summary}`.toLowerCase();
  for (const tool of categories) if (categoryPattern(tool)?.test(text)) labels.add(tool.name);
  for (const [re, add] of OTHER_LABELS) if (re.test(text)) add.forEach((l) => labels.add(l));

  // If we still only have agent-feedback, add enhancement as default type
  if (labels.size === 1) labels.add("enhancement");
  return [...labels];
}

/**
 * Labels that mean something on any tracker. Category labels ("blueprint",
 * "niagara") describe the ue-mcp core surface and are noise - or worse, newly
 * created clutter - on a plugin's repo.
 */
const PORTABLE_LABELS = new Set(["agent-feedback", "bug", "enhancement"]);

function labelsForRepo(labels: string[], repo: GitHubRepo): string[] {
  if (sameRepo(repo, CORE_REPO)) return labels;
  const kept = labels.filter((l) => PORTABLE_LABELS.has(l));
  return kept.length > 0 ? kept : ["agent-feedback"];
}

/**
 * The routing analysis, rendered for the issue body.
 *
 * Deliberately destination-independent: it states what the classifier found,
 * not where the report ended up. That keeps the posted bytes identical whether
 * the user accepts the suggested tracker or overrides it at the prompt, and it
 * still tells a core maintainer which plugin the report looks like it belongs to.
 */
function routingSection(routing: RoutingDecision | null): string[] {
  if (!routing) return [];
  const winner = routing.candidate ?? routing.suggestions[0];
  if (!winner) return [];
  const where = winner.repo ? ` (${repoSlug(winner.repo)})` : "";
  const lines = ["", "## Routing", `Matched plugin: **${winner.name}**${where} - confidence ${winner.confidence}.`];
  for (const r of winner.reasons.slice(0, 5)) lines.push(`- ${r}`);
  if (routing.note) lines.push(`- ${routing.note}`);
  return lines;
}

interface AssembledPayload {
  title: string;
  body: string;
  labels: string[];
  scrubHits: number;
}

interface PrivacyInputs {
  projectRoot?: string;
  projectName?: string;
  /** Roots of the other editors this server drives, scrubbed defensively. */
  otherProjectRoots?: string[];
  /** Names of the other editors this server drives, scrubbed defensively. */
  otherProjectNames?: string[];
}

/**
 * Roots and names of every editor this server drives except the submitting
 * one. Fed to the privacy scrub so a body that somehow carried another
 * project's identifiers cannot post them to a public tracker (#817).
 */
function otherSessionIdentifiers(ctx: ToolContext): {
  otherProjectRoots: string[];
  otherProjectNames: string[];
} {
  const roots: string[] = [];
  const names: string[] = [];
  for (const other of ctx.sessions?.list() ?? []) {
    if (other === ctx.session) continue;
    if (other.project.projectDir) roots.push(other.project.projectDir);
    if (other.project.projectName) names.push(other.project.projectName);
  }
  return { otherProjectRoots: roots, otherProjectNames: names };
}

function assemblePayload(
  title: string,
  summary: string,
  pythonWorkaround: string | undefined,
  idealTool: string | undefined,
  privacy: PrivacyInputs,
  routing: RoutingDecision | null = null,
  /** Which editor is submitting. Its workaround log is the only one bundled. */
  scope?: WorkaroundScopeSource,
  /** The categories a report can be labelled with: the addressed editor's graph. */
  categories: readonly ToolDef[] = [],
  /** False leaves the session log out; pythonWorkaround alone carries the call. */
  includeLog = true,
): AssembledPayload {
  const sections: string[] = ["## Summary", summary];

  if (idealTool) {
    sections.push("", "## Ideal Tool/Action", idealTool);
  }

  if (pythonWorkaround) {
    sections.push(
      "",
      "## Python Workaround Used",
      "```python",
      pythonWorkaround,
      "```",
    );
  }

  // Only the reporting MCP session's own calls on the reporting editor (#1997).
  const sessionWorkarounds = includeLog ? getWorkarounds(scope) : [];
  if (sessionWorkarounds.length > 0) {
    sections.push("", "## Session Workaround Log", `${sessionWorkarounds.length} execute_python call(s) this session:`, "");
    for (const w of sessionWorkarounds) {
      sections.push(
        `### ${w.timestamp}`,
        "```python",
        w.code,
        "```",
        w.resultSnippet ? `> Result: \`${w.resultSnippet}\`` : "",
        "",
      );
    }
  }

  sections.push(...routingSection(routing));

  sections.push("", "---", "*Submitted via ue-mcp agent feedback*");

  const rawBody = sections.join("\n");

  // Two-pass scrub. Order matters:
  //   1. Secret-shaped strings (PEMs, API tokens, JWTs, env-style secrets).
  //   2. Personal/project identifiers (project root path, home dir, project
  //      name, OS username). Applied second so a path that contained a
  //      secret-shaped substring has the secret redacted before we drop the
  //      surrounding path bytes.
  // The agent has no surface to bypass either pass - both are applied here
  // server-side before the body ever appears on the elicitation prompt or
  // crosses the GitHub API boundary.
  const secretsBody = scrubSecrets(rawBody);
  const privacyBody = privacyScrub(secretsBody.text, privacy);
  const secretsTitle = scrubSecrets(title);
  const privacyTitle = privacyScrub(secretsTitle.text, privacy);

  const allHits = [
    ...secretsBody.hits,
    ...privacyBody.hits,
    ...secretsTitle.hits,
    ...privacyTitle.hits,
  ];
  const scrubHits = allHits.reduce((n, h) => n + h.count, 0);

  if (scrubHits > 0) {
    warn(
      "feedback",
      `redacted ${scrubHits} string(s) before approval prompt: ${allHits.map((h) => `${h.rule}=${h.count}`).join(", ")}`,
    );
  }

  return {
    title: privacyTitle.text,
    body: privacyBody.text,
    // Inferred labels look at the (already-scrubbed) title + the
    // user-supplied summary. summary feeds keyword detection (blueprint,
    // niagara, etc.) which is structural classification, not user identity.
    labels: inferLabels(privacyTitle.text, summary, idealTool, categories),
    scrubHits,
  };
}

/** What the CALLER wants. Pure intent, two values. */
export type AuthorIntent = "user" | "bot";

function buildApprovalMessage(
  p: AssembledPayload,
  authorPromptLine: string,
  repo: GitHubRepo,
  routing: RoutingDecision | null,
): string {
  const lines: string[] = [
    "REVIEW BEFORE SUBMITTING - nothing has been posted yet.",
    "",
    `Approving this prompt posts a new issue to the PUBLIC ${repoSlug(repo)} GitHub`,
    "tracker with the exact content shown below. Decline to discard.",
    "",
    `Title  : ${p.title}`,
    `Tracker: ${repoSlug(repo)}`,
    `Labels : ${p.labels.join(", ")}`,
    `Author : ${authorPromptLine}`,
  ];

  const winner = routing?.candidate ?? routing?.suggestions[0];
  if (winner) {
    lines.push("", "── ROUTING ──────────────────────────────────");
    if (routing?.target === "plugin") {
      lines.push(
        `This looks like a ${winner.name} issue, not a ue-mcp core issue`,
        `(confidence: ${winner.confidence}), so it is aimed at that plugin's`,
        `own tracker. Switch the Tracker field below to send it to core instead.`,
      );
    } else {
      lines.push(
        `${winner.name} also matched this report (confidence: ${winner.confidence}).`,
        `It is aimed at ue-mcp core anyway${routing?.note ? ` - ${routing.note}` : "."}`,
      );
      if (winner.repo) {
        lines.push(`Switch the Tracker field below to file it against ${repoSlug(winner.repo)}.`);
      }
    }
    for (const r of winner.reasons.slice(0, 4)) lines.push(`  - ${r}`);
  }
  if (p.scrubHits > 0) {
    lines.push(
      "",
      `NOTE: ${p.scrubHits} secret-shaped string(s) were auto-redacted during scrub. Review the body carefully.`,
    );
  }
  lines.push("", "── BODY ─────────────────────────────────────", p.body, "── END BODY ─────────────────────────────────");
  return lines.join("\n");
}

/**
 * Kill switch. `UE_MCP_FEEDBACK_ROUTING=off` (or 0/false/no) pins every
 * submission to the core tracker and skips the registry lookup entirely, for
 * air-gapped runs or anyone who wants the old single-tracker behaviour.
 */
function routingDisabled(): boolean {
  return /^(0|off|false|no)$/i.test((readEnv("feedbackRouting") ?? "").trim());
}

/** The addressed editor's graph for routing, or none when its surface is not built. */
function builtInGraph(ctx: ToolContext): ToolDef[] | undefined {
  try {
    return ctx.getToolGraph?.();
  } catch {
    return undefined;
  }
}

async function resolveRouting(
  ctx: ToolContext,
  input: { title: string; summary: string; idealTool?: string; repo?: string },
): Promise<RoutingDecision | null> {
  if (routingDisabled()) return null;
  return routeFeedback({
    title: input.title,
    summary: input.summary,
    idealTool: input.idealTool,
    explicitRepo: input.repo,
    installed: ctx.getPlugins?.() ?? [],
    tools: builtInGraph(ctx),
  });
}

/** One line describing where a report is headed and why. */
function routingLine(routing: RoutingDecision | null, repo: GitHubRepo): string {
  if (!routing) return `${repoSlug(repo)} (routing disabled)`;
  const winner = routing.candidate ?? routing.suggestions[0];
  if (routing.target === "plugin" && routing.candidate) {
    return `${repoSlug(repo)} - matched ${routing.candidate.name} (${routing.candidate.confidence})`;
  }
  if (winner) return `${repoSlug(repo)} - ${routing.note ?? `${winner.name} matched but core owns this`}`;
  return repoSlug(repo);
}

/**
 * The response for every case where the elicitation gate could not reach a
 * human (#991). The report is already on disk by the time this runs.
 *
 * It hands the agent three doors and tells it to relay all of them rather
 * than pick. Door 1 (the prefilled link) needs nothing from the client, no
 * GitHub auth, and no CLI, so it is first. Door 3 exists for the user who
 * simply answers "yes, send it" in chat: the token lives in the report file,
 * not in this response, so the agent has to actually ask.
 */
function elicitationFallbackDirective(
  header: string,
  explanation: string[],
  report: FallbackReport,
  repo: GitHubRepo,
  code: string,
  extraContext: Record<string, unknown> = {},
) {
  const clickLine = report.url
    ? [
        `  1. Click to file it with the body already written:`,
        `     ${report.url}`,
        ...(report.urlTruncated
          ? [`     (that link carries as much of the body as a URL can hold - the rest`,
             `      is in the file above, paste it in before submitting)`]
          : []),
      ]
    : [
        `  1. Open https://github.com/${repoSlug(repo)}/issues/new and paste the report`,
        `     from the file above. The body is too long to survive a prefilled link,`,
        `     so no link is offered rather than one that would lose half of it.`,
      ];

  const lines = [
    header,
    ...explanation,
    ``,
    `Nothing was posted and nothing was lost. The full report is saved at:`,
    `  ${report.path}`,
    ``,
    `Relay ALL THREE of these to the user and let them choose:`,
    ...clickLine,
    `  2. Or run: npx ue-mcp feedback approve ${report.id}`,
    `  3. Or, if they just say "yes, submit it": the report file above starts with`,
    `     a confirmation token. Ask the user to read it out, then call`,
    `     feedback(submit) with confirmToken set to what they told you. That posts`,
    `     these exact bytes with no further prompting.`,
    ``,
    `Do not guess the token and do not read it out of the file yourself. It is the`,
    `user's answer, not yours.`,
  ];

  return directive(
    lines.join("\n"),
    {
      submitted: false,
      code,
      saved_report: report.path,
      pending_id: report.id,
      manual_url: report.url,
      url_truncated: report.urlTruncated,
      target_repo: repoSlug(repo),
      approve_with: `npx ue-mcp feedback approve ${report.id}`,
      ...extraContext,
    },
    {
      kind: "feedback.fallback",
      requiredActions: [
        "surface_prefilled_issue_url_to_user",
        "surface_saved_report_path_to_user",
        // Kept from #772: the agent must still ask the human in plain text.
        // What changed is that "yes" now has somewhere to go.
        "ask_user_in_text",
        "ask_user_for_confirm_token_before_retrying",
        "do_not_self_approve",
      ],
      context: { code, pending_id: report.id, saved_report: report.path, ...extraContext },
    },
  );
}

/** Where a post landed or was aimed, and what to hand back either way. */
interface SubmitTarget {
  repo: GitHubRepo;
  title: string;
  body: string;
  labels: string[];
  /** What authorized the post; it only changes the success line. */
  via: "approval" | "auto-approve" | "confirm-token";
  /** A saved report the post came from. Deleted on success, kept on failure. */
  pendingId?: string;
  /** Extra fields for the success result. */
  extra?: Record<string, unknown>;
}

const VIA_SUFFIX: Record<SubmitTarget["via"], string> = {
  approval: "",
  "auto-approve": " (auto-approved)",
  "confirm-token": " (confirmed by token)",
};

/**
 * The one rendering of a submitFeedback outcome. Every failure keeps the bytes
 * reachable through a prefilled link, and a saved report stays saved so its
 * token still works once whatever refused the post clears.
 */
function renderSubmitResult(ctx: ToolContext, result: SubmitResult, target: SubmitTarget) {
  const slug = repoSlug(target.repo);
  if (result.kind === "submitted") {
    if (target.pendingId) {
      deleteDeferred(target.pendingId);
      deleteFallbackReport(target.pendingId);
    }
    // The body has shipped, so drop the session log: a follow-up must not
    // re-bundle the same execute_python calls into a second issue.
    clearWorkarounds(ctx);
    recordPosted({
      title: target.title,
      repo: slug,
      number: result.number,
      url: result.url,
      author: result.authoredAs === "user" ? result.authoredBy : "bot",
      project: ctx.project?.projectName ?? null,
      ...(target.pendingId ? { savedId: target.pendingId } : {}),
    });
    const who = result.authoredAs === "user" ? `@${result.authoredBy}` : "bot";
    return {
      message: `Feedback submitted to ${slug} as ${who}${VIA_SUFFIX[target.via]}.`,
      issue_url: result.url,
      issue_number: result.number,
      authored_by: result.authoredBy,
      authored_as: result.authoredAs,
      labels: target.labels,
      target_repo: slug,
      ...(target.pendingId ? { pending_id: target.pendingId } : {}),
      ...target.extra,
    };
  }

  const manualUrl = newIssueUrl(target.repo, target.title, target.body);
  const kept = target.pendingId
    ? [``, `The report is still saved as ${target.pendingId}, and its token still works.`]
    : [];
  const pending = target.pendingId ? { pending_id: target.pendingId } : {};

  if (result.kind === "auth_required") {
    // A token cached when the call started, rejected by GitHub at post time
    // (revoked or expired mid-session). Surface the device flow to re-authorize.
    return directive(
      [
        `[FEEDBACK NOT POSTED - CACHED GITHUB TOKEN REJECTED]`,
        `GitHub rejected the cached OAuth token (revoked or expired). Re-authorize:`,
        ``,
        `  1. Open: ${result.verification_uri}`,
        `  2. Enter code: ${result.user_code}`,
        `  3. Authorize the ue-mcp-feedback app`,
        ``,
        `Code expires in ~${Math.round(result.expires_in / 60)} min.`,
        `Or re-run feedback(submit) with author="bot" to post anonymously instead.`,
        ...kept,
      ].join("\n"),
      {
        submitted: false,
        code: "auth_required",
        authRequired: true,
        verification_uri: result.verification_uri,
        user_code: result.user_code,
        expires_in: result.expires_in,
        ...pending,
      },
      {
        kind: "feedback.auth_required",
        requiredActions: ["surface_oauth_url_to_user"],
        context: { verification_uri: result.verification_uri, user_code: result.user_code },
      },
    );
  }

  if (result.kind === "bot_unavailable") {
    // Anonymous reports are signed by a hosted service so this package carries
    // no credentials. The bytes are still good, so offer the two doors that do
    // not need that service.
    return directive(
      [
        `[FEEDBACK NOT POSTED - ANONYMOUS SUBMISSION UNAVAILABLE]`,
        `${result.message}`,
        ``,
        `Anonymous reports are signed by a hosted service so this package`,
        `carries no credentials. That service did not take the report.`,
        ``,
        `Nothing was posted. Two options for the user:`,
        `  1. Open it manually (body prefilled): ${manualUrl}`,
        `  2. Run \`npx ue-mcp auth\`, then re-run feedback(submit) with author="user".`,
        ...kept,
        ``,
        `Surface both to the user; do not pick for them.`,
      ].join("\n"),
      {
        submitted: false,
        code: `bot_${result.code}`,
        target_repo: slug,
        manual_url: manualUrl,
        ...(result.retryAfter ? { retry_after: result.retryAfter } : {}),
        ...pending,
      },
      {
        kind: "feedback.blocked",
        requiredActions: ["surface_manual_issue_url_to_user", "offer_user_authored_submission"],
        context: { code: `bot_${result.code}` },
      },
    );
  }

  // repo_unavailable. Re-aiming an approved body at another tracker without
  // asking would post it somewhere the user did not agree to.
  return directive(
    [
      `[FEEDBACK NOT POSTED - TRACKER REFUSED THE ISSUE]`,
      `${result.repo} returned HTTP ${result.status}. Issues may be disabled there,`,
      `or your account cannot open them on that repo.`,
      ``,
      `Nothing was posted anywhere. Two options for the user:`,
      `  1. Open it manually (body prefilled): ${manualUrl}`,
      `  2. Re-run feedback(submit) with repo="${repoSlug(CORE_REPO)}" to file it on ue-mcp core.`,
      ...kept,
      ``,
      `Surface both to the user; do not pick for them.`,
    ].join("\n"),
    {
      submitted: false,
      code: "repo_unavailable",
      target_repo: result.repo,
      status: result.status,
      manual_url: manualUrl,
      ...pending,
    },
    {
      kind: "feedback.blocked",
      requiredActions: ["surface_manual_issue_url_to_user", "offer_core_tracker_fallback"],
      context: { code: "repo_unavailable", target_repo: result.repo, status: result.status },
    },
  );
}

/**
 * Second half of the confirmation-token path (#991).
 *
 * The user was handed a token in a saved report file because the approval
 * form never reached them. They read it back to the agent, so post the bytes
 * the token names. Nothing here consults the current call's params: the token
 * authorizes a specific saved report, and rebuilding the body from params
 * would post something the user never read.
 */
async function submitWithConfirmToken(ctx: ToolContext, token: string) {
  const entry = findByConfirmToken(token);
  if (!entry) {
    return directive(
      [
        `[FEEDBACK NOT SUBMITTED - UNKNOWN CONFIRMATION TOKEN]`,
        `No saved report on this machine carries the token "${token}".`,
        ``,
        `A token is printed at the top of the report file the server writes when the`,
        `approval form cannot be shown, and it is consumed the first time it posts.`,
        `Ask the user to re-read it from that file, or run \`npx ue-mcp feedback list\``,
        `to see what is still pending. Do NOT guess a token and do NOT read one out`,
        `of the file yourself.`,
      ].join("\n"),
      { submitted: false, code: "unknown_confirm_token" },
      {
        kind: "feedback.blocked",
        requiredActions: ["ask_user_to_reread_confirm_token", "do_not_guess_confirm_token"],
        context: { code: "unknown_confirm_token" },
      },
    );
  }

  // A report saved before submit checked the length would only be refused by the service (#1995).
  const tooLong = titleTooLong(entry.title);
  if (tooLong) {
    return directive(
      [
        `[FEEDBACK NOT SUBMITTED - TITLE TOO LONG]`,
        `${tooLong}`,
        `The report is still saved (id ${entry.id}). Edit its "title" field in the saved`,
        `.json, then hand the same token back, or file a new report with a shorter title.`,
      ].join("\n"),
      { submitted: false, code: "title_too_long", id: entry.id },
      {
        kind: "feedback.blocked",
        requiredActions: ["shorten_saved_report_title"],
        context: { code: "title_too_long" },
      },
    );
  }

  const repo = parseRepoSlug(entry.repo ?? null) ?? CORE_REPO;
  const useBot = entry.author === "bot";

  if (!useBot && !(await readUserAuth())) {
    const manualUrl = newIssueUrl(repo, entry.title, entry.body);
    return directive(
      [
        `[FEEDBACK NOT SUBMITTED - GITHUB AUTH REQUIRED]`,
        `The saved report is authored as your GitHub user and no OAuth token is`,
        `cached on this machine. The report is still saved (id ${entry.id}).`,
        ``,
        `Options for the user:`,
        `  1. Open it manually (body prefilled): ${manualUrl}`,
        `  2. Run \`npx ue-mcp auth\`, then hand the same token back again.`,
      ].join("\n"),
      {
        submitted: false,
        code: "auth_required",
        pending_id: entry.id,
        manual_url: manualUrl,
      },
      {
        kind: "feedback.blocked",
        requiredActions: ["run_npx_ue_mcp_auth_or_use_manual_url"],
        context: { code: "auth_required", pending_id: entry.id },
      },
    );
  }

  const result = await submitFeedback(entry.title, entry.body, entry.labels, { useBot, repo });
  return renderSubmitResult(ctx, result, {
    repo,
    title: entry.title,
    body: entry.body,
    labels: entry.labels,
    via: "confirm-token",
    pendingId: entry.id,
    extra: { confirmed_via: "confirm_token" },
  });
}

/** A report that passed validation, routed, assembled and scrubbed. */
interface PreparedSubmission {
  payload: AssembledPayload;
  routing: RoutingDecision | null;
  targetRepo: GitHubRepo;
  useBot: boolean;
  authorPromptLine: string;
  /** Save the report to disk for the three doors (#991). */
  saveFallback: (reason: string) => FallbackReport;
}

/**
 * Defer mode: the user opted out of the elicitation gate with
 * `npx ue-mcp feedback mode defer` (or the env override). The scrubbed
 * payload waits in ~/.ue-mcp/pending-feedback/ for `feedback list/approve`.
 */
function submitDefer(ctx: ToolContext, s: PreparedSubmission) {
  const entry = deferSubmission(
    {
      title: s.payload.title,
      body: s.payload.body,
      labels: labelsForRepo(s.payload.labels, s.targetRepo),
      repo: repoSlug(s.targetRepo),
      routing: routingLine(s.routing, s.targetRepo),
    },
    ctx.project?.projectName ?? null,
    s.useBot ? "bot" : "user",
  );
  clearWorkarounds(ctx);
  return {
    message: `Feedback deferred locally for later review (id ${entry.id}), aimed at ${repoSlug(s.targetRepo)}.`,
    deferred: true,
    id: entry.id,
    createdAt: entry.createdAt,
    mode: "defer",
    target_repo: repoSlug(s.targetRepo),
    routing: routingLine(s.routing, s.targetRepo),
    review_with: "npx ue-mcp feedback list",
  };
}

/**
 * Auto-approve mode: post the scrubbed body with no prompt. Opt-in via
 * config or env only; the agent has no surface to set it.
 */
async function submitAutoApprove(ctx: ToolContext, s: PreparedSubmission) {
  const post = (repo: GitHubRepo) =>
    submitFeedback(s.payload.title, s.payload.body, labelsForRepo(s.payload.labels, repo), { useBot: s.useBot, repo });
  let postedTo = s.targetRepo;
  let result = await post(postedTo);
  if (result.kind === "repo_unavailable" && !sameRepo(postedTo, CORE_REPO)) {
    // Nobody is at the keyboard in this mode. Losing the report because a
    // plugin tracker is closed is worse than filing it on core, where the
    // routing section still names the real owner.
    warn("feedback", `${result.repo} refused the issue (HTTP ${result.status}); falling back to ue-mcp core`);
    postedTo = CORE_REPO;
    result = await post(postedTo);
  }
  return renderSubmitResult(ctx, result, {
    repo: postedTo,
    title: s.payload.title,
    body: s.payload.body,
    labels: labelsForRepo(s.payload.labels, postedTo),
    via: "auto-approve",
    extra: {
      routing: routingLine(s.routing, postedTo),
      ...(sameRepo(postedTo, s.targetRepo) ? {} : { fell_back_to_core: true }),
      mode: "auto-approve",
    },
  });
}

/**
 * Interactive mode (default): block on an elicitation form that shows the
 * user the exact payload, and post only what they accepted.
 */
async function submitInteractive(ctx: ToolContext, s: PreparedSubmission) {
  const { payload, routing } = s;
  let targetRepo = s.targetRepo;
  // #772: a client that never renders the form still answers, and it answers
  // instantly. Time the round trip so an auto-decline can be reported as "no
  // form was shown" instead of being blamed on the user.
  const elicitStartedAt = Date.now();

  // A second tracker only appears in the form when there actually is one to
  // choose. With no plugin candidate the schema is a single optional field.
  const altCandidate = routing?.target === "plugin"
    ? routing.suggestions.find((c) => c.repo) ?? null
    : (routing?.suggestions ?? []).find((c) => c.repo) ?? null;
  const altRepo: GitHubRepo | null =
    routing?.target === "plugin" ? CORE_REPO : (altCandidate?.repo ?? null);
  const altLabel =
    routing?.target === "plugin"
      ? `${repoSlug(CORE_REPO)} (ue-mcp core)`
      : altCandidate
        ? `${repoSlug(altCandidate.repo!)} (${altCandidate.name})`
        : "";

  let elicitResult;
  try {
    // The caller checked the capability, so the gate exists here.
    elicitResult = await ctx.elicit!({
      message: buildApprovalMessage(payload, s.authorPromptLine, targetRepo, routing),
      // The form's own Accept and Decline carry the decision. The one field
      // is optional revisions:
      //
      //   Decline / cancel         -> discard
      //   Accept, empty revisions  -> post the body as shown
      //   Accept, revisions filled -> notes go back to the agent; nothing
      //                               posts until a fresh approval
      requestedSchema: {
        type: "object",
        properties: {
          revisions: {
            type: "string",
            title: "Submit with revisions (optional)",
            description:
              "Leave EMPTY and click Accept to submit the body as shown. Fill in to ask the agent to rewrite the body per these notes - nothing posts until you re-approve the revised body. Click Decline to discard.",
          },
          // Tracker override. The body is identical either way: the routing
          // section states what was matched, not where it landed.
          ...(altRepo
            ? {
                destination: {
                  type: "string" as const,
                  title: "Tracker",
                  description: `Where the issue is filed. Defaults to ${repoSlug(targetRepo)}.`,
                  enum: [repoSlug(targetRepo), repoSlug(altRepo)],
                  enumNames: [
                    `${repoSlug(targetRepo)}${routing?.target === "plugin" ? ` (${routing.candidate?.name})` : " (ue-mcp core)"}`,
                    altLabel,
                  ],
                  default: repoSlug(targetRepo),
                },
              }
            : {}),
        },
      },
    });
  } catch (e) {
    const msg = e instanceof Error ? e.message : String(e);
    // The client took the request and threw. No human saw anything, so the
    // report goes to disk and comes back as a link (#991).
    const report = s.saveFallback(`client rejected the elicitation request: ${msg}`);
    return elicitationFallbackDirective(
      `[FEEDBACK NOT SUBMITTED - APPROVAL PROMPT FAILED]`,
      [
        `The MCP client rejected the elicitation request: ${msg}`,
        `Nobody saw a form, so this is NOT the user refusing.`,
      ],
      report,
      targetRepo,
      "elicitation_failed",
      { message: msg },
    );
  }

  const revisions =
    typeof elicitResult.content?.revisions === "string"
      ? elicitResult.content.revisions.trim()
      : "";

  // Honour a tracker flip, but only to one of the two repos the form offered.
  const chosen =
    typeof elicitResult.content?.destination === "string"
      ? elicitResult.content.destination.trim()
      : "";
  if (chosen && altRepo && chosen === repoSlug(altRepo)) {
    targetRepo = altRepo;
  }

  if (elicitResult.action !== "accept") {
    // #772: no human reads a form and clicks Decline in under a second. A
    // response that fast means the client resolved the request itself.
    const elapsedMs = Date.now() - elicitStartedAt;
    // Overridable so both branches are testable without sleeping, and so an
    // operator on a slow-but-real client can tune it. 0 disables it.
    const configured = Number(readEnv("elicitMinHumanMs"));
    const noHumanCouldRespondMs = Number.isFinite(configured) && configured >= 0 ? configured : 1000;
    if (noHumanCouldRespondMs > 0 && elapsedMs < noHumanCouldRespondMs) {
      // #991: without a saved report this answer led nowhere on a client that
      // cannot render the form, and the report was lost.
      const report = s.saveFallback(
        `client auto-answered "${elicitResult.action}" in ${elapsedMs}ms without rendering a form`,
      );
      return elicitationFallbackDirective(
        `[FEEDBACK NOT SUBMITTED - NO APPROVAL FORM WAS SHOWN]`,
        [
          `The MCP client answered "${elicitResult.action}" in ${elapsedMs}ms, which is too fast for a human to have seen a form.`,
          `Treat this as the client not supporting or not rendering elicitation, NOT as the user refusing.`,
        ],
        report,
        targetRepo,
        "form_not_presented",
        { action: elicitResult.action, elapsedMs },
      );
    }

    const reasonCode =
      elicitResult.action === "decline"
        ? "user_declined_form"
        : elicitResult.action === "cancel"
          ? "user_cancelled"
          : "user_did_not_approve";
    return directive(
      [
        `[FEEDBACK NOT SUBMITTED - USER DECLINED]`,
        `Reason: ${reasonCode} (action="${elicitResult.action}")`,
        ``,
        `The user reviewed the prompt and clicked Decline. Do not retry.`,
        `Resume the user's task.`,
      ].join("\n"),
      { submitted: false, code: reasonCode, action: elicitResult.action },
      {
        kind: "feedback.declined",
        requiredActions: ["do_not_retry_feedback_submit", "resume_user_task"],
        context: { code: reasonCode, action: elicitResult.action },
      },
    );
  }

  if (revisions) {
    // Approved in principle, but the body is to be rewritten first. The
    // agent revises and calls again, which shows a fresh approval prompt.
    return directive(
      [
        `[FEEDBACK NEEDS REVISION BEFORE SUBMIT]`,
        ``,
        `The user approved in principle but filled in the revisions field.`,
        `Nothing has been posted. Revision notes from the user:`,
        ``,
        revisions,
        ``,
        `Revise the title/summary/pythonWorkaround/idealTool to address`,
        `these notes and call feedback(submit) again. The user will see`,
        `a fresh approval prompt for the revised body.`,
      ].join("\n"),
      {
        submitted: false,
        code: "revisions_requested",
        revisions,
      },
      {
        kind: "feedback.revisions_requested",
        requiredActions: [
          "revise_submission_per_user_notes",
          "call_feedback_submit_again_with_revised_payload",
        ],
        context: { revisions },
      },
    );
  }

  // The bytes the user saw are the bytes posted, under the authorship the
  // prompt promised.
  const labels = labelsForRepo(payload.labels, targetRepo);
  const result = await submitFeedback(payload.title, payload.body, labels, { useBot: s.useBot, repo: targetRepo });
  return renderSubmitResult(ctx, result, {
    repo: targetRepo,
    title: payload.title,
    body: payload.body,
    labels,
    via: "approval",
    extra: { routing: routingLine(routing, targetRepo) },
  });
}

/** feedback(submit): validate, route and assemble, then hand off by mode. */
/**
 * feedback(submit), with reports this machine already posted under a close
 * title named on the answer (#1996), so an agent can see it may be filing the
 * same gap again and point at the existing issue instead.
 */
async function submit(ctx: ToolContext, params: Record<string, unknown>) {
  const title = typeof params.title === "string" ? params.title : "";
  const similar = title ? similarPosted(title) : [];
  const out = await submitReport(ctx, params);
  if (similar.length === 0 || typeof out !== "object" || out === null) return out;
  const note = similar.map((s) => ({ title: s.title, issue_url: s.url, posted_at: s.postedAt, similarity: s.similarity }));
  const holder = isDirectiveResponse(out) ? out.result : out;
  if (typeof holder === "object" && holder !== null && !Array.isArray(holder)) {
    (holder as Record<string, unknown>).similar_posted = note;
    (holder as Record<string, unknown>).similar_posted_note =
      "This machine already posted reports with a close title. If one of them is the same gap, comment there instead of filing again.";
  }
  return out;
}

async function submitReport(ctx: ToolContext, params: Record<string, unknown>) {
  // #991: a token the user read out of a saved report posts the STORED bytes,
  // not whatever is in params now, so the body cannot drift after approval.
  const confirmToken = (params.confirmToken as string | undefined) ?? "";
  if (confirmToken.trim()) {
    return submitWithConfirmToken(ctx, confirmToken.trim());
  }

  const title = (params.title as string | undefined) ?? "";
  const summary = (params.summary as string | undefined) ?? "";
  const pythonWorkaround = params.pythonWorkaround as string | undefined;
  const idealTool = params.idealTool as string | undefined;
  // Enum, default "user" per the schema. Missing == "user".
  const author: AuthorIntent = params.author === "bot" ? "bot" : "user";
  const includeLog = params.includeWorkarounds !== "none";

  const rejection = validateSubmission(title, summary, pythonWorkaround, idealTool, getWorkarounds(ctx).length);
  if (rejection) {
    clearWorkarounds(ctx);
    return directive(
      [
        `[FEEDBACK REJECTED - DO NOT RETRY]`,
        `Reason (${rejection.code}): ${rejection.message}`,
        ``,
        `This was rejected only for being placeholder/spam-shaped, not for lacking`,
        `a python workaround (none is required). Do NOT call feedback(submit) again`,
        `with a modified title, a placeholder, or a meta-apology issue. If you have a`,
        `genuine, specific gap to report, file it once with a real title and summary;`,
        `otherwise move on with the user's actual task.`,
      ].join("\n"),
      { submitted: false, code: rejection.code, message: rejection.message },
      {
        kind: "feedback.rejected",
        requiredActions: ["do_not_retry_feedback_submit", "resume_user_task"],
        context: { code: rejection.code },
      },
    );
  }

  // Auto-approve and defer opt out of the elicitation gate, so only
  // interactive mode needs the client to support it.
  const mode = resolveFeedbackMode(ctx);

  // Never fatal: a registry that is down or unreachable resolves to core.
  let routing: RoutingDecision | null = null;
  try {
    routing = await resolveRouting(ctx, { title, summary, idealTool, repo: params.repo as string | undefined });
  } catch (e) {
    warn("feedback", "routing lookup failed; filing against ue-mcp core", e);
  }
  const targetRepo: GitHubRepo = routing?.repo ?? CORE_REPO;

  const payload = assemblePayload(
    title,
    summary,
    pythonWorkaround,
    idealTool,
    {
      projectRoot: ctx.project?.projectDir ?? undefined,
      projectName: ctx.project?.projectName ?? undefined,
      ...otherSessionIdentifiers(ctx),
    },
    routing,
    ctx,
    builtInGraph(ctx) ?? [],
    includeLog,
  );

  // The saved report now holds the session's calls, so the next report starts
  // from an empty log rather than carrying the same calls again (#1997).
  const saveFallback = (reason: string): FallbackReport => {
    const report = writeFallbackReport({
      title: payload.title,
      body: payload.body,
      labels: labelsForRepo(payload.labels, targetRepo),
      repo: targetRepo,
      routing: routingLine(routing, targetRepo),
      project: ctx.project?.projectName ?? null,
      author,
      reason,
    });
    clearWorkarounds(ctx);
    return report;
  };

  // Asked as a capability, not as "is there a function": the server builds
  // the gate before any client connects, so ctx.elicit is always defined.
  if (mode === "interactive" && !clientAdvertisesElicitation(ctx.elicit)) {
    const report = saveFallback("client did not advertise the elicitation capability");
    return elicitationFallbackDirective(
      `[FEEDBACK NOT SUBMITTED - NO APPROVAL CHANNEL]`,
      [
        `This MCP client did not advertise the \`elicitation\` capability, so the`,
        `server cannot show the user the approval form for posting to a public`,
        `tracker. That is a client limitation, NOT the user refusing.`,
      ],
      report,
      targetRepo,
      "elicitation_unsupported",
      { message: "MCP client did not advertise the elicitation capability" },
    );
  }

  // author="user" needs a cached token; never silently substitute the bot.
  let authorPromptLine = "ue-mcp-feedback bot (anonymous)";
  if (author === "user") {
    const cached = await readUserAuth();
    if (!cached) {
      return directive(
        [
          `[FEEDBACK BLOCKED - GITHUB AUTH REQUIRED]`,
          `author="user" requires a cached GitHub OAuth token, and none is cached on this machine.`,
          ``,
          `Either:`,
          `  - Run \`npx ue-mcp auth\` to authorize as your GitHub user, then re-call`,
          `  - Re-call feedback(submit) with author="bot" to post anonymously instead`,
          ``,
          `Nothing was posted.`,
        ].join("\n"),
        {
          submitted: false,
          code: "auth_required",
          message: "GitHub OAuth token required for author=\"user\".",
        },
        {
          kind: "feedback.blocked",
          requiredActions: ["run_npx_ue_mcp_auth_or_call_with_author_bot"],
          context: { code: "auth_required" },
        },
      );
    }
    authorPromptLine = `your GitHub user @${cached.login}`;
  }

  const prepared: PreparedSubmission = {
    payload,
    routing,
    targetRepo,
    useBot: author === "bot",
    authorPromptLine,
    saveFallback,
  };
  if (mode === "defer") return submitDefer(ctx, prepared);
  if (mode === "auto-approve") return submitAutoApprove(ctx, prepared);
  return submitInteractive(ctx, prepared);
}

/** The feedback(submit) fields a python workaround report fills in, named where the schema declares them. */
export const WORKAROUND_REPORT_FIELDS = ["title", "summary", "pythonWorkaround", "idealTool"] as const;

export const feedbackTool: ToolDef = categoryTool(
  "feedback",
  "Submit feedback when a native tool falls short: a missing action, a wrong result, a crash, or a gap you had to work around with execute_python. A python workaround is a common trigger but is not required. Reports are routed to the tracker that owns the surface - ue-mcp core, or the plugin listed in the plugin registry that provides it - by consulting the published plugin registry.",
  {
    submit: {
      kind: "handler",
      effect: "mutate",
      offline: "Posts to a GitHub tracker. It needs the network and a user approval prompt, not an editor.",
      addressesServer: true,
      params: { required: ["title", "summary"], optional: ["pythonWorkaround", "idealTool", "includeWorkarounds", "author", "repo", "confirmToken"] },
      description:
        "Submit feedback about a tool gap (missing action, wrong behavior, crash, or a case you had to work around). Provide a specific title and a summary; pythonWorkaround and idealTool are optional enrichment, not prerequisites. Checks the plugin registry first and files against the owning plugin's repo when one matches, then blocks on an MCP elicitation prompt that asks the USER (not the agent) to approve or decline the exact payload - and to override the tracker - before anything is posted to GitHub. If the client cannot show that form (it never advertised elicitation, it throws, or it auto-answers in milliseconds without rendering anything), nothing is lost: the report is written to disk and the result carries a prefilled GitHub issue URL for the user to click.",
      handler: submit,
    },

    route: {
      kind: "handler",
      effect: "read",
      offline: "Answers where an issue would land from the plugin registry on disk.",
      params: { required: ["title", "summary"], optional: ["idealTool", "repo"] },
      description:
        "Dry run the tracker routing for a report without posting anything. Returns the repo the issue would be filed against, the matched plugin (if any), and why. Use it when you are unsure whether a gap belongs to ue-mcp core or to an installed/published plugin.",
      handler: async (ctx: ToolContext, params: Record<string, unknown>) => {
        const title = (params.title as string | undefined) ?? "";
        const summary = (params.summary as string | undefined) ?? "";
        const idealTool = params.idealTool as string | undefined;

        if (routingDisabled()) {
          return {
            target: "core",
            target_repo: repoSlug(CORE_REPO),
            routing_enabled: false,
            message: "Routing is disabled (UE_MCP_FEEDBACK_ROUTING). Everything files against ue-mcp core.",
          };
        }

        const decision = await routeFeedback({
          title,
          summary,
          idealTool,
          explicitRepo: params.repo as string | undefined,
          installed: ctx.getPlugins?.() ?? [],
          tools: builtInGraph(ctx),
        });

        return {
          target: decision.target,
          target_repo: repoSlug(decision.repo),
          confidence: decision.candidate?.confidence ?? null,
          matched_plugin: decision.candidate
            ? {
                name: decision.candidate.name,
                slug: decision.candidate.slug,
                package: decision.candidate.packageName,
                repo: decision.candidate.repo ? repoSlug(decision.candidate.repo) : null,
                installed: decision.candidate.installed,
                reasons: decision.candidate.reasons,
              }
            : null,
          suggestions: decision.suggestions.map((s) => ({
            name: s.name,
            slug: s.slug,
            repo: s.repo ? repoSlug(s.repo) : null,
            confidence: s.confidence,
            reasons: s.reasons,
          })),
          core_anchor: decision.coreAnchor,
          registry_reachable: decision.catalogAvailable,
          note: decision.note,
          message:
            decision.target === "plugin"
              ? `This report belongs on ${repoSlug(decision.repo)} (${decision.candidate?.name}). Call feedback(submit) as usual - it routes there on its own.`
              : `This report belongs on ${repoSlug(CORE_REPO)}.`,
        };
      },
    },
  },
  {
    title: z
      .string()
      .describe("Short title describing the tool gap, 10 to 200 characters (do not include project-specific details)."),
    summary: z
      .string()
      .describe("What the user was trying to accomplish and why the native tool couldn't handle it."),
    pythonWorkaround: z
      .string()
      .optional()
      .describe("The execute_python code that was used as a workaround."),
    idealTool: z
      .string()
      .optional()
      .describe("What tool/action should have handled this natively (e.g. 'blueprint(action=set_variable_default)')."),
    includeWorkarounds: z
      .enum(["session", "none"])
      .optional()
      .describe(
        'Whether the report carries the Session Workaround Log. "session" (default): the execute_python calls this session made on this editor since its last report. "none": leave the log out, so pythonWorkaround alone carries the call behind the gap.',
      ),
    author: z
      .enum(["user", "bot"])
      .optional()
      .describe(
        'Who the issue is authored by. "user" (default): credit me - requires a cached GitHub OAuth token. "bot": anonymous as the ue-mcp-feedback bot.',
      ),
    repo: z
      .string()
      .optional()
      .describe(
        'Override the tracker, as "owner/name". Leave it off: submit picks the right repo from the plugin registry on its own. Only ue-mcp core and repos owned by registered plugins are accepted; anything else is ignored and the report files against core.',
      ),
    confirmToken: z
      .string()
      .optional()
      .describe(
        "Confirmation token the USER read out of a saved report file, after a call where the client could not show the approval form. Passing it posts that saved report verbatim and ignores every other parameter. Never invent one and never read one out of the file yourself: it is the user's approval, not yours.",
      ),
  },
  // Not offered with the other categories: init asks about feedback on its own,
  // since it gives the agent a tool that posts to a public tracker behind user approval.
  { label: { alwaysOn: true } },
);
