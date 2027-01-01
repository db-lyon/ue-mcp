// @session independent: A numbered, bounded event log. No editor is involved.
/**
 * The daemon's event stream: every event gets the next id, a bounded window is
 * kept, and a reader resumes from the last id it saw (SSE Last-Event-ID). The
 * UI holds no state of its own; this is what it rebuilds from.
 *
 * The daemon publishes only the types DAEMON_EVENT_TYPES declares; an
 * extension's events are named for it (publishFor).
 */
import { EventLog as FlowkitEventLog } from "@db-lyon/flowkit/daemon";
import type { DaemonEventType } from "../contract/daemon.js";

export const EventLog = FlowkitEventLog<DaemonEventType>;
export type EventLog = FlowkitEventLog<DaemonEventType>;
