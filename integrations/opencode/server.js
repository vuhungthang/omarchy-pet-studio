import { spawn } from "node:child_process";
import { existsSync } from "node:fs";
import { createConnection } from "node:net";
import { basename, join } from "node:path";

const project = basename(process.cwd() || "workspace");

function ensureDaemon() {
    const app = process.env.OMARCHY_PET_STUDIO
        || join(process.env.HOME || "", ".local/bin/omarchy-pet-studio");
    try {
        const child = spawn(app, ["daemon"], { detached: true, stdio: "ignore" });
        child.unref();
    } catch {
    }
}

function send(session, activity, detail = "") {
    const runtime = process.env.XDG_RUNTIME_DIR;
    if (!runtime)
        return Promise.resolve();
    const socketPath = join(runtime, "omarchy-pet-studio.sock");
    if (!existsSync(socketPath))
        ensureDaemon();
    return new Promise((resolve) => {
        const connect = (attempt) => {
            let retrying = false;
            const socket = createConnection(socketPath);
            socket.setTimeout(150, () => socket.destroy());
            socket.on("error", () => {
                socket.destroy();
                if (attempt === 0) {
                    retrying = true;
                    ensureDaemon();
                    setTimeout(() => connect(1), 250);
                } else {
                    resolve();
                }
            });
            socket.once("close", () => {
                if (!retrying)
                    resolve();
            });
            socket.once("connect", () => {
                socket.end(JSON.stringify({
                    session: `opencode:${session}`,
                    activity,
                    agent: "opencode",
                    label: "OpenCode",
                    project,
                    detail,
                    pid: process.pid,
                }) + "\n");
            });
        };
        connect(0);
    });
}

const lifecycle = new Map([
    ["session.execution.started", "working"],
    ["session.execution.succeeded", "complete"],
    ["session.execution.failed", "failed"],
    ["session.execution.interrupted", "clear"],
    ["session.deleted", "clear"],
]);
const requests = new Map([
    ["permission.asked", ["permission", true]],
    ["permission.replied", ["permission", false]],
    ["form.created", ["form", true]],
    ["form.replied", ["form", false]],
    ["form.cancelled", ["form", false]],
]);

export default {
    id: "omarchy-pet-studio-activity",
    setup(ctx) {
        if (typeof ctx.event?.subscribe !== "function")
            return;

        const controller = new AbortController();
        const pending = new Map();
        const owners = new Map();

        async function consume() {
            for await (const { type, data } of ctx.event.subscribe({ signal: controller.signal })) {
                if (controller.signal.aborted)
                    break;

                if (lifecycle.has(type) && typeof data?.sessionID === "string") {
                    const { sessionID } = data;
                    for (const id of pending.get(sessionID) ?? [])
                        owners.delete(id);
                    pending.delete(sessionID);
                    const kind = type === "session.execution.started" ? "Turn started"
                        : type === "session.execution.succeeded" ? "Turn finished"
                        : type === "session.execution.failed" ? "Run failed"
                        : type === "session.execution.interrupted" ? "Interrupted"
                        : "Session closed";
                    await send(sessionID, lifecycle.get(type), kind);
                    continue;
                }

                const request = requests.get(type);
                if (!request)
                    continue;
                const [kind, opened] = request;
                const details = data?.form ?? data;
                const requestID = details?.id ?? details?.requestID ?? details?.permissionID ?? details?.formID;
                if (typeof requestID !== "string")
                    continue;
                const key = `${kind}:${requestID}`;
                const session = opened ? details.sessionID : owners.get(key);
                if (typeof session !== "string" || session === "global")
                    continue;

                const waiting = pending.get(session) ?? new Set();
                if (opened) {
                    waiting.add(key);
                    pending.set(session, waiting);
                    owners.set(key, session);
                    await send(session, "waiting", kind === "permission" ? "Needs approval" : "Needs input");
                } else {
                    owners.delete(key);
                    waiting.delete(key);
                    if (!waiting.size) {
                        pending.delete(session);
                        await send(session, "working", "Resumed");
                    }
                }
            }
        }

        const consuming = consume().catch(() => {});
        return async () => {
            controller.abort();
            await consuming;
        };
    },
};
