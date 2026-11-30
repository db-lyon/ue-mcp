// @session independent: Pure redaction with no context to scope.
// Best-effort redaction for strings that get posted to a public GitHub issue
// via feedback(submit). The agent assembles the body from session state, so
// we cannot rely on a human reviewer catching pasted credentials before they
// land in the issue body. This is a safety net, not a guarantee: novel token
// shapes will pass through. Tighten as new patterns show up in the wild.

import { redactSecretValues } from "../core/secret-values.js";

interface SecretRule {
  name: string;
  re: RegExp;
  /** Redact only the first capture group, keeping the rest of the match. */
  group?: boolean;
}

const RULES: SecretRule[] = [
  // GitHub PATs and App tokens. All current prefixes are 4 chars + underscore.
  { name: "github-token", re: /\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{20,}\b/g },
  { name: "github-pat", re: /\bgithub_pat_[A-Za-z0-9_]{20,}\b/g },
  // AWS access key IDs (the secret is paired with these in env files).
  { name: "aws-access-key", re: /\b(?:AKIA|ASIA)[0-9A-Z]{16}\b/g },
  // Slack legacy + bot tokens.
  { name: "slack-token", re: /\bxox[abprs]-[0-9A-Za-z-]{10,}\b/g },
  // Stripe live/test secret keys.
  { name: "stripe-key", re: /\bsk_(?:live|test)_[A-Za-z0-9]{16,}\b/g },
  // GitLab personal access tokens.
  { name: "gitlab-token", re: /\bglpat-[0-9A-Za-z_-]{20,}/g },
  // npm automation and publish tokens.
  { name: "npm-token", re: /\bnpm_[A-Za-z0-9]{36}\b/g },
  // Google API keys.
  { name: "google-api-key", re: /\bAIza[0-9A-Za-z_-]{35}/g },
  // SendGrid keys: SG.<id>.<secret>.
  { name: "sendgrid-key", re: /\bSG\.[A-Za-z0-9_-]{16,}\.[A-Za-z0-9_-]{16,}/g },
  // Anthropic API keys.
  { name: "anthropic-key", re: /\bsk-ant-[A-Za-z0-9_-]{20,}\b/g },
  // OpenAI project, service-account and admin keys, which carry - and _.
  { name: "openai-project-key", re: /\bsk-(?:proj|svcacct|admin)-[A-Za-z0-9_-]{20,}/g },
  // OpenAI keys (broad - matches the visible prefix; intentionally narrow on
  // length to keep false positives manageable).
  { name: "openai-key", re: /\bsk-[A-Za-z0-9]{32,}\b/g },
  // JWTs (header.payload.signature).
  { name: "jwt", re: /\beyJ[A-Za-z0-9_-]{10,}\.eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\b/g },
  // PEM-encoded private keys.
  {
    name: "private-key",
    re: /-----BEGIN (?:RSA |EC |OPENSSH |DSA |PGP |ENCRYPTED |)?PRIVATE KEY-----[\s\S]*?-----END (?:RSA |EC |OPENSSH |DSA |PGP |ENCRYPTED |)?PRIVATE KEY-----/g,
  },
  // The password in scheme://user:password@host.
  { name: "url-credentials", re: /\b[a-z][a-z0-9+.-]*:\/\/[^\s:/@]+:([^\s@/]+)@/gi, group: true },
  // Generic key/value assignments where the key name screams "secret", bare
  // or quoted as in JSON and YAML ("api_key": "...").
  // Captures up to the next whitespace/quote so multi-word secrets don't leak.
  {
    name: "env-style-secret",
    re: /\b(?:[A-Z][A-Z0-9_]*?_)?(?:SECRET|TOKEN|API[_-]?KEY|PASSWORD|PASSWD|PRIVATE[_-]?KEY|ACCESS[_-]?KEY|CLIENT[_-]?SECRET|AUTH[_-]?TOKEN|BEARER)[A-Z0-9_]*["']?\s*[:=]\s*["']?([^"'\s]{6,})["']?/gi,
    group: true,
  },
];

export interface ScrubResult {
  text: string;
  hits: Array<{ rule: string; count: number }>;
}

export function scrubSecrets(input: string): ScrubResult {
  const hits: Array<{ rule: string; count: number }> = [];
  // Values the plugin secret store holds go first, whatever their shape: a
  // service's key that no rule below was written for.
  const known = redactSecretValues(input, "[REDACTED]");
  let text = known.text;
  if (known.count > 0) hits.push({ rule: "plugin-secret", count: known.count });
  for (const rule of RULES) {
    let count = 0;
    text = text.replace(rule.re, (match, ...args) => {
      count += 1;
      // Where only the captured value is sensitive, keep what surrounds it so
      // reviewers can see which variable or URL was redacted.
      if (rule.group) {
        const value = args[0] as string;
        const idx = match.lastIndexOf(value);
        return match.slice(0, idx) + "[REDACTED]" + match.slice(idx + value.length);
      }
      return "[REDACTED]";
    });
    if (count > 0) hits.push({ rule: rule.name, count });
  }
  return { text, hits };
}
