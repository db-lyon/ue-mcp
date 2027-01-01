// @session independent: Holds the objects daemon extensions provide to each other in process. No editor is involved.
import { ExtensionServices as Services } from "@db-lyon/flowkit/daemon";
import { warn } from "../core/log.js";

export class ExtensionServices extends Services {
  constructor() {
    super((owner, id, error) => warn("extension", `${owner}'s watcher for service ${id} threw`, error));
  }
}
