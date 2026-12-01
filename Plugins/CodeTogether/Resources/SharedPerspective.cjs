const readline = require("node:readline");
const { dirname, join } = require("node:path");
const { mkdir, readFile, readdir, rename, rm, writeFile } = require("node:fs/promises");
const { createRequire } = require("node:module");
const { createConnection } = require("node:net");

const runtime = process.argv[2];
const { openLocalSession } = require(join(runtime, "src", "startLocalSession.ts"));
const { LocalSessionConnection } = require(join(runtime, "src", "LocalSessionIpc.ts"));
const { LocalUserProfile } = require(join(runtime, "src", "LocalUserProfile.ts"));
const { SharedServer } = require(join(runtime, "src", "SharedServer.ts"));
const { openModerationStore } = require(join(runtime, "src", "ModerationStore.ts"));
const { discoverLocalSessions, localSessionDirectory, parseEndpoint } = require(join(runtime, "src", "LocalDiscovery.ts"));
const { createHash, randomInt, randomUUID } = require("node:crypto");
const WebSocket = createRequire(join(runtime, "package.json"))("ws");
const { withCodePermissions } = require("./code-permissions.cjs");
const { DeveloperSceneRelay, event: followEvent, ping, pingScene } = require("./DeveloperSceneRelay.cjs");
const { SceneGuides, type: guideType } = require("./SceneGuides.cjs");
const { AgentWorkspace } = require("./AgentWorkspace.cjs");
const { SessionAgents, event: aiType } = require("./SessionAgents.cjs");

console.log = (...values) => console.error(...values);
const maxUsersKey = "code-together.session.max-users";
const lastHostKey = "code-together.unreal.last-host";
const hostedDirectory = join(process.env.SHARED_PERSPECTIVE_PROFILE_DIR ?? join(dirname(localSessionDirectory()), "profile"), "hosted");
const managedDirectory = join(dirname(hostedDirectory), "managed-servers");
const sessionIdPattern = /^[a-f0-9]{8}-(?:[a-f0-9]{4}-){3}[a-f0-9]{12}$/i;
const validLimit = value => Number.isInteger(value) && value >= 2 && value <= 2147483647;
const sessionName = value => typeof value === "string" && value.trim().length > 0 && value.length <= 80 && !/[\r\n\0]/.test(value);

class HostedServer extends withCodePermissions(SharedServer, { coreOnly: true }) {
    constructor(options, maxUsers) {
        super(options);
        this.settings = options;
        this.developerScene = new DeveloperSceneRelay(this);
        this.maxUsers = maxUsers;
        this.sceneGuides = new SceneGuides((socket, message) => this.send(socket, message), client => this.memberRole(client));
        this.sessionAgents = new SessionAgents(this, () => this.settings.name);
    }

    send(socket, message) {
        if (message.type === "session.info") {
            message.data.maxUsers = this.maxUsers;
            message.data.userCount = new Set(Array.from(this.clients.values(), client => client.user)).size;
        }
        super.send(socket, message);
    }

    handleJoin(socket, message) {
        if (message.route === "server" && this.pending.has(socket)) {
            const active = new Set(Array.from(this.clients.values(), client => client.user));
            const existing = this.userKeys.get(this.joinMemberKey(socket, message.data));
            if (active.size >= this.maxUsers && !active.has(existing)) {
                this.rejectJoin(socket, "The session has reached its maximum number of users.", message.requestId);
                return;
            }
            this.data.set(maxUsersKey, String(this.maxUsers));
            this.data.set(guideType, "1");
            this.data.set(followEvent, "1");
            this.data.set(ping, "1");
            this.data.set(aiType, "1");
            const requested = message.data?.color;
            if (!existing && typeof requested === "string" && /^#[0-9a-f]{6}$/i.test(requested)) {
                const used = new Set(Array.from(active, user => user.color?.toLowerCase()));
                let color = requested.toLowerCase();
                while (used.has(color)) color = "#" + randomInt(0x1000000).toString(16).padStart(6, "0");
                // Identity proofs cover the original request. Apply the fallback only after admission.
                super.handleJoin(socket, message);
                const admitted = this.getClient(socket);
                if (admitted && color !== requested.toLowerCase()) {
                    super.updateUserProfile(admitted, { data: { color } });
                }
                return;
            }
        }
        super.handleJoin(socket, message);
    }

    updateUserProfile(client, message) {
        const color = message.data?.color;
        if (typeof color === "string" && Array.from(this.clients.values()).some(other =>
            other.user !== client.user && other.user.color?.toLowerCase() === color.toLowerCase())) {
            this.error(client.socket, "That session color is already taken.", message.requestId);
            return;
        }
        super.updateUserProfile(client, message);
    }

    updateStringData(client, message) {
        if (message.type === "session.data.set" && [maxUsersKey, guideType, aiType, followEvent, ping].includes(message.data?.key)) {
            this.error(client.socket, "Only the host can change this setting.", message.requestId);
            return;
        }
        super.updateStringData(client, message);
    }

    handleJSON(client, message) {
        if (message.type === followEvent) this.developerScene.handle(client, message);
        else if (message.type === ping || message.type === pingScene) this.developerScene.handlePing(client, message);
        else if (message.type === guideType) this.sceneGuides.handle(client, message);
        else if (message.type === aiType)
            void this.sessionAgents.handle(client, message);
        else super.handleJSON(client, message);
    }

    async publishAi(enabled = shareWorkspace) {
        await this.sessionAgents.setWorkspace(enabled ? sharedWorkspace : null);
    }

    onDisconnect(socket, publishModeration) {
        this.sceneGuides.remove(this.getClient(socket));
        super.onDisconnect(socket, publishModeration);
    }

    updateSettings({ name, maxUsers, password }) {
        if (!sessionName(name) || !validLimit(maxUsers) || (password !== undefined && (typeof password !== "string" || password.length > 256)))
            throw new Error("Enter a session name, a maximum of at least two users, and a password of up to 256 characters.");
        this.settings.name = name.trim();
        if (password !== undefined) this.settings.password = password;
        this.maxUsers = maxUsers;
        const value = String(maxUsers);
        this.data.set(maxUsersKey, value);
        this.broadcast({ type: "session.data.changed", route: "all", data: { key: maxUsersKey, value } });
    }
}

const input = readline.createInterface({ input: process.stdin });
const profile = new LocalUserProfile();
let client;
let host;
let closing = false;
let attaching;
let lastSavedSnapshot;
let refreshing;
let shareWorkspace = false;
const workspace = new AgentWorkspace(process.argv[3], emit);
const sharedWorkspace = { snapshot: () => workspace.snapshot(true), ask: options => workspace.ask(options) };

function emit(frame) {
    if (!closing) process.stdout.write(JSON.stringify(frame) + "\n");
}

async function attach(start) {
    if (client) return;
    if (attaching) {
        await attaching.catch(() => {});
        if (client || !start || closing) return;
    }
    const operation = connect(start);
    attaching = operation;
    try { await operation; }
    finally { if (attaching === operation) attaching = undefined; }
}

async function connect(start) {
    const connection = await (start ? openLocalSession() : LocalSessionConnection.open());
    if (closing) {
        connection.close();
        return;
    }
    client = connection;
    let joined = false;
    connection.on("event", event => {
        if (client !== connection) return;
        emit(event);
        if (event.type === "joined") joined = true;
        if (joined && event.type === "state" && event.state.app === "joined" && event.state.server) {
            joined = false;
            void profile.recordVisit(event.state.server).then(savedServers).catch(problem);
        }
    });
    connection.on("closed", error => {
        if (client !== connection) return;
        client = undefined;
        emit({ type: "disconnected" });
        if (error) problem(error);
    });
    emit({ type: "state", state: connection.state });
    await savedServers();
}

function problem(error) {
    if (!closing) emit({ type: "problem", reason: error instanceof Error ? error.message : String(error) });
}

async function savedServers() {
    const [favorites, visited, lastHost] = await Promise.all([
        profile.getFavoriteServers(), profile.getVisitedServers(), profile.getPreference(lastHostKey)
    ]);
    const ids = new Set([...favorites, ...visited].map(entry => entry.sessionId).filter(id => typeof id === "string" && sessionIdPattern.test(id)));
    const hosted = Object.fromEntries((await Promise.all(Array.from(ids, async id => {
        try {
            const entry = JSON.parse(await readFile(join(hostedDirectory, id.toLowerCase() + ".json"), "utf8"));
            if (sessionName(entry?.name) && Number.isInteger(entry.port) && entry.port > 0 && entry.port <= 65535)
                return [id, { name: entry.name, port: entry.port, maxUsers: validLimit(entry.maxUsers) ? entry.maxUsers : 16,
                    passwordRequired: entry.passwordRequired === true }];
        } catch { /* An endpoint without readable local host history can still be joined. */ }
        return null;
    }))).filter(Boolean));
    const local = await localServers();
    const online = {};
    const endpoints = [...new Set([...favorites, ...visited].map(entry => entry.url))];
    for (let index = 0; index < endpoints.length; index += 8) {
        await Promise.all(endpoints.slice(index, index + 8).map(async url => { online[url] = await probe(url); }));
    }
    const snapshot = { type: "saved", favorites, visited, lastHost, hosted, local, online };
    const serialized = JSON.stringify(snapshot);
    if (serialized !== lastSavedSnapshot) {
        lastSavedSnapshot = serialized;
        emit(snapshot);
    }
}

function probe(url) {
    return new Promise(resolve => {
        let socket;
        try { socket = new WebSocket(url, { handshakeTimeout: 600, maxPayload: 65536, followRedirects: false }); }
        catch { resolve(null); return; }
        const timeout = setTimeout(() => finish(null), 700);
        function finish(info) {
            clearTimeout(timeout);
            resolve(info);
            socket.terminate();
        }
        socket.on("error", () => finish(null));
        socket.once("close", () => finish(null));
        socket.once("message", (raw, binary) => {
            try {
                const { type, route, data } = JSON.parse(raw.toString());
                if (!binary && type === "session.info" && route === "sender" && typeof data?.name === "string" &&
                    typeof data.sessionId === "string" && Number.isSafeInteger(data.clientCount)) {
                    finish({ name: data.name, sessionId: data.sessionId, mode: data.mode, passwordRequired: data.passwordRequired === true,
                        maxUsers: validLimit(data.maxUsers) ? data.maxUsers : undefined,
                        userCount: Number.isSafeInteger(data.userCount) ? data.userCount : undefined });
                    return;
                }
            } catch { /* A saved endpoint can be unavailable or speak an unrelated protocol. */ }
            finish(null);
        });
    });
}

async function localServers() {
    const names = await readdir(managedDirectory).catch(() => []);
    const records = (await Promise.all(names.filter(id => /^[a-f0-9]{32}$/i.test(id)).map(async id => {
        try {
            const directory = join(managedDirectory, id);
            const [record, status, sessionId, settings] = await Promise.all([
                readFile(join(directory, "server.json"), "utf8").then(JSON.parse),
                readFile(join(directory, "status"), "utf8"),
                readFile(join(directory, "session-id"), "utf8").then(value => value.trim()).catch(() => ""),
                readFile(join(directory, "settings-pipe"), "utf8").then(JSON.parse).catch(() => null)
            ]);
            const port = Number(status);
            if (!Number.isInteger(port) || port < 1 || port > 65535 || !sessionIdPattern.test(sessionId)) return null;
            const url = "ws://127.0.0.1:" + port;
            const info = await probe(url);
            return info?.sessionId === sessionId && { ...info, url, port, managedId: id, standalone: record.Standalone === true,
                canEdit: sessionIdPattern.test(settings?.id ?? "") && /^[a-f0-9]{64}$/i.test(settings?.key ?? "") };
        } catch { return null; }
    }))).filter(Boolean);
    for (const entry of await discoverLocalSessions()) {
        if (records.some(record => record.sessionId === entry.sessionId)) continue;
        const registered = await readFile(join(localSessionDirectory(), entry.sessionId + ".json"), "utf8").catch(() => "");
        if (registered && entry.url === "ws://127.0.0.1:" + entry.port) {
            const own = host?.sessionId === entry.sessionId;
            records.push({ ...entry, standalone: false, own, canEdit: own });
        }
    }
    return records.sort((a, b) => a.port - b.port);
}

async function updateManagedHost(server, options) {
    const { name, maxUsers, password } = options;
    if (!sessionName(name) || !validLimit(maxUsers) || (password !== undefined && (typeof password !== "string" || password.length > 256)))
        throw new Error("Enter a valid session name, user limit, and password.");
    const { id, key } = JSON.parse(await readFile(join(managedDirectory, server.managedId, "settings-pipe"), "utf8"));
    if (!sessionIdPattern.test(id ?? "") || !/^[a-f0-9]{64}$/i.test(key ?? "")) throw new Error("The local host settings service is unavailable.");
    await new Promise((resolve, reject) => {
        const socket = createConnection("\\\\.\\pipe\\CodeTogether-HostSettings-" + id);
        let reply = "";
        const finish = error => { socket.destroy(); if (error) reject(error); else resolve(); };
        socket.setEncoding("utf8");
        socket.setTimeout(2500, () => finish(new Error("The local host settings service did not respond.")));
        socket.once("connect", () => socket.write(JSON.stringify({ name, maxUsers, password, key }) + "\n"));
        socket.once("error", finish);
        socket.once("end", () => finish(new Error("The host closed its settings service.")));
        socket.on("data", chunk => {
            reply += chunk;
            if (reply.includes("\n") || reply.length > 8192)
                finish(reply.trim() === "ok" ? null : new Error("The host rejected the session settings."));
        });
    });
}

async function publishHost() {
    const { name, password } = host.settings;
    const entry = { port: host.port, name, maxUsers: host.maxUsers, passwordRequired: !!password };
    const id = host.sessionId;
    emit({ type: "host", sessionId: id, ...entry });
    await Promise.all([profile.setPreference(lastHostKey, entry), (async () => {
        await mkdir(hostedDirectory, { recursive: true });
        const destination = join(hostedDirectory, id + ".json");
        const temporary = destination + "." + randomUUID() + ".tmp";
        await writeFile(temporary, JSON.stringify(entry), { flag: "wx" });
        await rename(temporary, destination);
    })()]).then(savedServers).catch(problem);
}

async function request(frame) {
    if (frame.op === "aiShare") {
        if (!host || client?.state.app !== "joined" || client.state.server?.sessionId !== host.sessionId)
            throw new Error("Join the Unreal session hosted by this editor to share its workspace.");
        if (frame.options?.enabled === true && !workspace.connector) throw new Error("Start or join an AI workspace first.");
        const enabled = frame.options?.enabled === true;
        await host.publishAi(enabled);
        shareWorkspace = enabled;
        emit({ type: "aiSharing", value: shareWorkspace });
        return;
    }
    if (frame.op === "aiAsk") {
        void workspace.ask(frame.options).then(reply => emit({ type: "aiReply", ...reply })).catch(error =>
            emit({ type: "aiError", reason: error.message ?? "The workspace request failed." }));
        return;
    }
    if (frame.op?.startsWith("ai")) {
        await workspace.request(frame.op, frame.options);
        if ((frame.op === "aiStop" || frame.op === "aiStopConnector")) {
            shareWorkspace = false;
            emit({ type: "aiSharing", value: false });
        }
        if (frame.op === "aiResync") {
            if (client?.state.app === "joined")
                await client.send({ type: "code-together.ai", route: "server", data: { state: "list" } });
            emit({ type: "aiFeedback", reason: shareWorkspace ? "Workspace refreshed for the session." : "Workspace refreshed." });
        }
        if (host && frame.op === "aiResync" && shareWorkspace) await host.sessionAgents.resync();
        else if (host && (shareWorkspace || frame.op === "aiStop" || frame.op === "aiStopConnector") && frame.op !== "aiStatus")
            await host.publishAi();
        return;
    }
    switch (frame.op) {
        case "start":
            if (!client) await attach(true);
            return;
        case "join": {
            if (!client) await attach(true);
            const options = { ownerApp: "unreal", capabilities: ["chat", "activity"], ...frame.options };
            if (options.url && !parseEndpoint(options.url)) throw new Error("Enter a valid server address and port.");
            await client.join(options);
            return;
        }
        case "host": {
            if (!client) await attach(true);
            if (host || client.state.phase !== "idle") throw new Error("Finish or leave the current session before hosting.");
            const { port, name, password, maxUsers = 16, scriptGrant = "" } = frame.options;
            if (scriptGrant && (typeof scriptGrant !== "string" || !/^[A-Za-z0-9_-]{32,128}$/.test(scriptGrant)))
                throw new Error("Use 32–128 letters, numbers, dashes, or underscores for the script grant token.");
            const workspaceScopes = scriptGrant ? [{ scopeId: 1, token: scriptGrant, capabilities: ["code"] }] : [];
            if (!Number.isInteger(port) || port < 1 || port > 65535 || !sessionName(name) || !validLimit(maxUsers) ||
                (password !== undefined && (typeof password !== "string" || password.length > 256)))
                throw new Error("Enter a session name, a valid port, and a maximum of at least two users.");
            if ((await localServers()).some(session => !session.standalone))
                throw new Error("A hosted server is already running on this computer.");
            const moderation = await openModerationStore(join(process.argv[3], "Moderation-" + port + ".json"), "hosted");
            const server = new HostedServer({ port, name: name.trim(), password: password ?? "", mode: "hosted", moderation, workspaceScopes }, maxUsers);
            try { await server.ready; }
            catch (error) { await server.close().catch(() => {}); throw error; }
            if (closing) { await server.close(); return; }
            host = server;
            await publishHost();
            if (closing) return;
            try {
                await client.join({ ownerApp: "unreal", capabilities: ["chat", "activity"], url: `ws://127.0.0.1:${server.port}`,
                    sessionId: server.sessionId, username: frame.options.username, color: frame.options.color, password });
            } catch (error) {
                await server.close();
                host = undefined;
                emit({ type: "host", port: 0 });
                throw error;
            }
            return;
        }
        case "hostSettings": {
            if (client?.state.app !== "joined") throw new Error("Join the local host before editing settings.");
            const sessionId = client.state.server?.sessionId;
            if (host && sessionId === host.sessionId) {
                host.updateSettings(frame.options);
                await publishHost();
            } else {
                const managed = (await localServers()).find(server => server.sessionId === sessionId && server.canEdit);
                if (!managed) throw new Error("Session settings are editable from the local host.");
                await updateManagedHost(managed, frame.options);
                await savedServers();
            }
            return;
        }
        case "stopHost":
            if (!host) return;
            if (client?.state.server?.sessionId === host.sessionId) await client.leave();
            await host.close();
            host = undefined;
            shareWorkspace = false;
            emit({ type: "aiSharing", value: false });
            emit({ type: "host", port: 0 });
            return;
        case "leave":
            if (client) {
                const sessionId = client.state.server?.sessionId;
                const managed = sessionId && (await localServers()).find(server => server.sessionId === sessionId && server.managedId && !server.standalone);
                if (managed) await writeFile(join(managedDirectory, managed.managedId, "stop"), "");
                await client.leave();
            }
            return;
        case "stopManaged": {
            const id = frame.options?.id;
            if (typeof id !== "string" || !/^[a-f0-9]{32}$/i.test(id)) throw new Error("Unknown local server.");
            const server = (await localServers()).find(item => item.managedId === id);
            if (!server) throw new Error("The local server is no longer running.");
            await writeFile(join(managedDirectory, id, "stop"), "");
            return;
        }
        case "send":
            if (!client || client.state.app !== "joined") throw new Error("Join this session in Unreal first.");
            await client.send(frame.message);
            return;
        case "favorite":
            if (!parseEndpoint(frame.server?.url)) throw new Error("Invalid saved endpoint.");
            await profile.setFavoriteServer(frame.server, frame.enabled === true);
            await savedServers();
            return;
        case "saved":
            await savedServers();
            return;
        case "forget": {
            const endpoint = parseEndpoint(frame.options?.url);
            if (!endpoint) throw new Error("Invalid saved endpoint.");
            const file = createHash("sha256").update(endpoint.url).digest("hex") + ".json";
            await rm(join(dirname(hostedDirectory), "visited", file), { force: true });
            await savedServers();
            return;
        }
        default:
            throw new Error("Unknown Unreal adapter operation.");
    }
}

let pending = Promise.resolve();
input.on("line", line => {
    pending = pending.then(async () => {
        const frame = JSON.parse(line);
        try { await request(frame); emit({ type: "result", id: frame.id, ok: true }); }
        catch (error) {
            if (frame.op?.startsWith("ai"))
                emit({ type: "aiError", reason: error.message ?? "The workspace request failed." });
            else
                problem(error);
            emit({ type: "result", id: frame.id, ok: false });
        }
    }).catch(problem);
});
input.once("close", () => {
    closing = true;
    clearInterval(observe);
    client?.close();
    workspace.close();
    void host?.close();
});
pending = attach(false).catch(() => { emit({ type: "disconnected" }); return savedServers().catch(problem); })
    .then(() => closing ? undefined : workspace.check()).catch(problem);
let refreshingAi;
const observe = setInterval(() => {
    if (closing) return;
    if (!client) void attach(false).catch(() => {});
    if (!refreshingAi) {
        refreshingAi = pending.then(() => closing ? undefined : workspace.check()).catch(() => {}).finally(() => { refreshingAi = undefined; });
        pending = refreshingAi;
    }
    if (!refreshing) refreshing = savedServers().catch(problem).finally(() => { refreshing = undefined; });
}, 3000);
