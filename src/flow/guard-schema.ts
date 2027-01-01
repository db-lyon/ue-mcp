// @session per-session: What a guard declaration is, shared by the manifest and ue-mcp.yml.
export {
  GUARD_SCOPES, GuardScopeSchema, GuardHookSchema, GuardDeclarationSchema, GuardsSchema,
  type GuardScopeName as GuardScope, type GuardHook, type GuardDeclaration, type GuardDeclarations,
} from "@db-lyon/flowkit/guard";
