// @session independent: Process-wide approvers registered by daemon extensions, asked per task of a run that names one. The run carries its own session; the approver is told no editor.
import { StepApprovals } from "@db-lyon/flowkit/guard";
export { parseStepApproval, type FlowStepApprovalSpec } from "@db-lyon/flowkit/guard";

const approvals = new StepApprovals();
export const registerFlowStepApprover = approvals.register.bind(approvals);
export const withStepApproval = approvals.guard.bind(approvals);
