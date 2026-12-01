const assert = require("node:assert/strict");
const { spawn } = require("node:child_process");
const { EventEmitter, once } = require("node:events");
const { randomUUID } = require("node:crypto");
const http = require("node:http");
const { mkdir, mkdtemp, readFile, rm, writeFile } = require("node:fs/promises");
const net = require("node:net");
const { tmpdir } = require("node:os");
const { join, resolve } = require("node:path");
const { pathToFileURL } = require("node:url");
const readline = require("node:readline");
const test = require("node:test");
const { setTimeout: delay } = require("node:timers/promises");

const runtime = process.env.CODE_TOGETHER_TEST_RUNTIME;
const bridge = resolve(__dirname, "../Plugins/CodeTogether/Resources/SharedPerspective.cjs");
const unityHost = resolve(__dirname, "../../code-together-Unity/Code Together Unity Adapter/Packages/com.blueteamgames.code-together/Editor/UI/ManagedServer.mjs");
const { mergeUnityProfiles } = require("../Plugins/CodeTogether/Resources/AgentWorkspace.cjs");

test("Unreal imports older Unity profiles without replacing local agents or carrying over write access", () => {
    const existing = [{ id: "local", nickname: "Original" }];
    const profiles = [
        { model: "Codex", nickname: "Cody", mode: "off", allowEdits: true },
        { model: "ChatGPT", nickname: "Reviewer", modelId: "gpt-4.1-mini", dailyRequests: 12 },
        { model: "Grok", nickname: "original", modelId: "test" },
        { model: "Custom", nickname: "Unsupported" },
        { model: "ChatGPT", nickname: "Unconfigured" }
    ];
    const imported = mergeUnityProfiles(existing, profiles, "Unreal project");
    assert.deepEqual(imported.map(agent => agent.nickname), ["Original", "Cody", "Reviewer"]);
    assert.equal(imported[1].model, "Default");
    assert.equal(imported[1].mode, "off");
    assert.equal(imported[1].allowEdits, false);
    assert.equal(imported[1].projectDirectory, "Unreal project");
    assert.equal(imported[2].dailyRequests, 12);
    assert.deepEqual(mergeUnityProfiles(imported, profiles, "Unreal project"), imported);
});

function waitFor(events, name, predicate, buffer = []) {
    const existing = buffer.find(predicate);
    if (existing) return Promise.resolve(existing);
    return new Promise((resolve, reject) => {
        const timeout = setTimeout(() => {
            events.off(name, receive);
            reject(new Error("Timed out waiting for " + name + ": " + JSON.stringify(buffer.slice(-8))));
        }, 5000);
        function receive(value) {
            if (!predicate(value)) return;
            clearTimeout(timeout);
            events.off(name, receive);
            resolve(value);
        }
        events.on(name, receive);
    });
}

test("Unity's managed host shares a workspace with an Unreal participant over the session protocol",
    { skip: process.platform !== "win32" || !runtime || !require("node:fs").existsSync(unityHost), timeout: 20000 }, async () => {
        const directory = await mkdtemp(join(tmpdir(), "CodeTogetherUnityAgents-"));
        const managed = join(directory, "profile", "managed-servers", "test");
        await mkdir(managed, { recursive: true });
        const token = "d4".repeat(32);
        const calls = [];
        const { createAgentConnector } = await import(pathToFileURL(resolve(__dirname, "../../code-together/cli/agent-connector.mjs")));
        const connector = createAgentConnector({ directory, config: { workspaces: [{ id: "game", name: "Unity workspace",
            applications: [{ id: "unity", token }], agents: [{ id: "builder", nickname: "Builder", model: "fixture" }] }] },
            runAgent: async input => { calls.push(input); return "Unity hosted reply"; } });
        connector.listen(0, "127.0.0.1");
        await once(connector, "listening");
        const loader = join(runtime, "node_modules", "tsx", "dist");
        require(join(loader, "cjs", "index.cjs"));
        const { SharedClient } = require(join(runtime, "src", "SharedClient.ts"));
        const { LocalUserProfile } = require(join(runtime, "src", "LocalUserProfile.ts"));
        const host = spawn(process.execPath, ["--import", pathToFileURL(join(loader, "loader.mjs")).href, unityHost, join(runtime, "src"),
            managed, "0", "Unity AI test"], { windowsHide: true, stdio: "inherit", env: { ...process.env,
                SHARED_PERSPECTIVE_DISCOVERY_DIR: join(directory, "sessions"), SHARED_PERSPECTIVE_PROFILE_DIR: join(directory, "profile") } });
        let unreal;
        try {
            async function hostFile(name) {
                for (let i = 0; i < 100; i++) {
                    const value = await readFile(join(managed, name), "utf8").catch(error => {
                        if (error.code !== "ENOENT") throw error;
                    });
                    if (value != null) return value;
                    assert.equal(host.exitCode, null, "Unity managed host stopped");
                    await delay(50);
                }
                throw new Error("Unity managed server did not create " + name);
            }
            const port = await hostFile("status");
            assert.match(port, /^\d+$/);
            const { id, key } = JSON.parse(await hostFile("settings-pipe"));
            async function share(attachment, settingsKey = key) {
                const socket = net.createConnection("\\\\.\\pipe\\CodeTogether-HostSettings-" + id);
                socket.setTimeout(3000, () => socket.destroy(new Error("Host settings timed out")));
                await once(socket, "connect");
                socket.write(JSON.stringify({ key: settingsKey, agentWorkspace: attachment }) + "\n");
                const response = await once(socket, "data");
                socket.end();
                return String(response[0]).trim();
            }
            const attachment = { url: "http://127.0.0.1:" + connector.address().port, token };
            assert.match(await share(attachment, "00".repeat(32)), /not authorized/i);
            assert.equal(await share(attachment), "ok");
            unreal = new SharedClient({ url: "ws://127.0.0.1:" + port, ownerApp: "unreal", username: "Unreal reviewer",
                profile: new LocalUserProfile(join(directory, "unreal")) });
            const joined = await waitFor(unreal, "joined", () => true);
            const type = "code-together.ai";
            assert.ok(joined.sessionData.some(([key, value]) => key === type && value === "1"));
            const roster = waitFor(unreal, "message", frame => frame.type === type && frame.data.state === "workspace");
            unreal.send({ type, route: "server", data: { state: "list" } });
            const workspace = (await roster).data.workspace;
            assert.equal(workspace.agents[0].nickname, "Builder");
            assert.ok(!JSON.stringify(workspace).includes(token));
            assert.equal(calls.length, 0);
            const reply = waitFor(unreal, "message", frame => frame.type === type && frame.data.state === "reply");
            unreal.send({ type, route: "server", data: { state: "ask", agent: "builder", prompt: "Review the scene" } });
            assert.equal((await reply).data.reply, "Unity hosted reply");
            assert.match(calls[0].prompt, /"adapter":"unreal"/);
            const unshared = waitFor(unreal, "message", frame => frame.type === type && frame.data.workspace?.connected === false);
            assert.equal(await share(null), "ok");
            await unshared;
        } finally {
            unreal?.close();
            if (host.exitCode == null && host.signalCode == null) {
                const exited = once(host, "exit");
                await writeFile(join(managed, "stop"), "");
                if (!await Promise.race([exited.then(() => true), delay(1500, false)])) {
                    host.kill();
                    await exited;
                }
            }
            await new Promise(accept => connector.close(accept));
            await rm(directory, { recursive: true, force: true });
        }
    });

test("Unreal hosts, shares agents, exchanges scene data and rehosts shared history",
    { skip: process.platform !== "win32" || !runtime, timeout: 25000 }, async () => {
        const dir = await mkdtemp(join(tmpdir(), "CodeTogetherUnreal-"));
        const loader = join(runtime, "node_modules", "tsx", "dist", "cjs", "index.cjs");
        require(loader);
        const { listenLocalSession, LocalSessionConnection } = require(join(runtime, "src", "LocalSessionIpc.ts"));
        const { LocalUserProfile } = require(join(runtime, "src", "LocalUserProfile.ts"));
        const { SharedClient } = require(join(runtime, "src", "SharedClient.ts"));
        const { SharedServer } = require(join(runtime, "src", "SharedServer.ts"));
        const envKeys = {
            SHARED_PERSPECTIVE_PROFILE_DIR: join(dir, "profile"),
            SHARED_PERSPECTIVE_DISCOVERY_DIR: join(dir, "sessions")
        };
        const original = Object.fromEntries(Object.keys(envKeys).map(key => [key, process.env[key]]));
        Object.assign(process.env, envKeys);
        let ipc, child, unity, remote, denied, observer, standalone, companionHost, settingsPipe, modelServer;
        try {
            ipc = await listenLocalSession();
            const reserve = net.createServer().listen(0, "127.0.0.1");
            await once(reserve, "listening");
            const port = reserve.address().port;
            await new Promise((resolve, reject) => reserve.close(error => error ? reject(error) : resolve()));

            const importLoader = pathToFileURL(join(runtime, "node_modules", "tsx", "dist", "loader.mjs")).href;
            child = spawn(process.execPath, ["--import", importLoader, bridge, runtime, dir], {
                env: process.env, windowsHide: true, stdio: ["pipe", "pipe", "inherit"]
            });
            const frames = [];
            const events = new EventEmitter();
            readline.createInterface({ input: child.stdout }).on("line", line => {
                const frame = JSON.parse(line);
                frames.push(frame);
                events.emit("frame", frame);
            });
            let frameStart = 0;
            const expect = predicate => waitFor(events, "frame", predicate, frames.slice(frameStart));
            let id = 0;
            const request = async (op, fields = {}) => {
                const current = ++id;
                child.stdin.write(JSON.stringify({ op, id: current, ...fields }) + "\n");
                const result = await expect(frame => frame.type === "result" && frame.id === current);
                assert.equal(result.ok, true, JSON.stringify(frames.findLast(frame => frame.type === "problem")));
            };
            // A Unity-compatible host and companion adapter can exist before Unreal joins.
            companionHost = new SharedServer({ port: 0, name: "Existing Unity host", password: "", mode: "hosted" });
            await companionHost.ready;
            const companionUrl = "ws://127.0.0.1:" + companionHost.port;
            const managedId = "a1".repeat(16);
            const managed = join(envKeys.SHARED_PERSPECTIVE_PROFILE_DIR, "managed-servers", managedId);
            await mkdir(managed, { recursive: true });
            await writeFile(join(managed, "server.json"), JSON.stringify({ Name: "Existing Unity host", Standalone: false }));
            await writeFile(join(managed, "status"), String(companionHost.port));
            await writeFile(join(managed, "session-id"), companionHost.sessionId);
            const pipeId = randomUUID();
            const settingsKey = "01".repeat(32);
            await writeFile(join(managed, "settings-pipe"), JSON.stringify({ id: pipeId, key: settingsKey }));
            let settingsRequest;
            settingsPipe = net.createServer(socket => {
                readline.createInterface({ input: socket }).once("line", line => {
                    settingsRequest = JSON.parse(line);
                    socket.end(settingsRequest.key === settingsKey ? "ok\n" : "rejected\n");
                });
            }).listen("\\\\.\\pipe\\CodeTogether-HostSettings-" + pipeId);
            await once(settingsPipe, "listening");
            const sharedProfile = new LocalUserProfile();
            await sharedProfile.recordVisit({ url: companionUrl, name: "Existing Unity host", sessionId: companionHost.sessionId });
            await request("saved");
            const discovery = await expect(frame => frame.type === "saved" && frame.visited.some(entry => entry.url === companionUrl) &&
                frame.local?.some(entry => entry.sessionId === companionHost.sessionId));
            assert.equal(discovery.online[companionUrl].name, "Existing Unity host");
            assert.equal(discovery.local.find(entry => entry.url === companionUrl).managedId, managedId);
            assert.equal(discovery.local.find(entry => entry.url === companionUrl).canEdit, true);
            assert.equal(JSON.stringify(discovery).includes(settingsKey), false);
            unity = await LocalSessionConnection.open();
            await unity.join({ ownerApp: "unity", url: companionUrl, username: "Kevin" });
            await expect(frame => frame.type === "state" && frame.state.phase === "active" && frame.state.app === "idle" &&
                frame.state.server?.name === "Existing Unity host");
            await request("join");
            await expect(frame => frame.type === "state" && frame.state.app === "joined" && frame.state.server?.sessionId === companionHost.sessionId);
            await request("hostSettings", { options: { name: "Renamed from Unreal", maxUsers: 48 } });
            assert.deepEqual(settingsRequest, { name: "Renamed from Unreal", maxUsers: 48, key: settingsKey });
            await unity.leave();
            const idleMarker = frames.findLastIndex(frame => frame.type === "state" && frame.state.phase === "active");
            await waitFor(events, "frame", frame => frame.type === "state" && frame.state.phase === "idle", frames.slice(idleMarker + 1));
            unity.close();
            unity = undefined;
            await request("stopManaged", { options: { id: managedId } });
            assert.equal(await readFile(join(managed, "stop"), "utf8"), "");
            await companionHost.close();
            companionHost = undefined;
            await request("forget", { options: { url: companionUrl } });
            assert.equal((await sharedProfile.getVisitedServers()).some(entry => entry.url === companionUrl), false);
            frameStart = frames.length;

            const scriptGrant = "test_only_grant_for_following_in_visual_studio";
            await request("host", { options: { port, name: "Unreal test", username: "Kevin", color: "#AABBCC", password: "testing", maxUsers: 2, scriptGrant } });
            const joined = await expect(frame => frame.type === "joined");
            const userId = joined.result.userId;
            assert.equal(joined.result.accepted, true);
            assert.equal(joined.result.sessionData.find(([key]) => key === "code-together.session.max-users")[1], "2");
            await expect(frame => frame.message?.type === "session.moderation.state" && frame.message.data.role === "owner");
            const aiType = "code-together.ai";
            const script = resolve(__dirname, "../../code-together/cli/agent-connector.mjs");
            await request("aiStart", { options: { script } });
            await expect(frame => frame.type === "aiWorkspace" && frame.workspace.connected && frame.workspace.agents.length === 0);
            await request("aiSave", { options: { nickname: "Chat Example", provider: "ChatGPT", model: "gpt-4.1-mini", mode: "off" } });
            await request("aiSave", { options: { nickname: "Work Example", provider: "Codex", model: "Default", mode: "off" } });
            const aiLocal = await expect(frame => frame.type === "aiWorkspace" && frame.workspace.agents.length === 2);
            assert.equal(aiLocal.workspace.editable, true);
            assert.equal(aiLocal.workspace.agents.every(agent => agent.mode === "off" && !agent.ready), true);
            await request("aiShare", { options: { enabled: true } });

            unity = await LocalSessionConnection.open();
            const unityFrames = [];
            unity.on("event", event => unityFrames.push(event));
            const expectUnity = predicate => waitFor(unity, "event", predicate, unityFrames);
            await unity.join({ ownerApp: "unity", capabilities: ["chat", "activity"], username: "Different name" });
            assert.equal((await expectUnity(frame => frame.type === "joined")).result.userId, userId);
            await unity.send({ type: aiType, route: "server", data: { state: "list" } });
            const unityWorkspace = await expectUnity(frame => frame.message?.type === aiType && frame.message.data.workspace?.connected);
            assert.equal(unityWorkspace.message.data.workspace.agents.length, 2);
            const combined = await expect(frame => frame.type === "roster" && frame.users.some(user => user.clients.length === 2));
            assert.equal(combined.users.length, 1);
            assert.equal(combined.users[0].username, "Kevin");
            assert.deepEqual(combined.users[0].clients.map(client => client.ownerApp).sort(), ["unity", "unreal"]);

            const endpoint = "ws://127.0.0.1:" + port;
            remote = new SharedClient({ url: endpoint, password: "testing", ownerApp: "unreal", username: "Remote",
                color: "#AABBCC", capabilities: ["chat", "activity", "code"], scopeGrants: [{ scopeId: 1, token: scriptGrant }],
                profile: new LocalUserProfile(join(dir, "remote")) });
            const remoteJoin = await waitFor(remote, "joined", () => true);
            assert.notEqual(remoteJoin.userId, userId);
            assert.deepEqual(remoteJoin.scopeIds, [1]);
            const guideType = "code-together.unreal.scene-guide";
            const scene = "/Unreal/" + "01".repeat(16);
            const otherScene = "/Unreal/" + "02".repeat(16);
            const guideId = "ab".repeat(16);
            const pieceId = "cd".repeat(16);
            const points = Buffer.alloc(24);
            points.writeFloatLE(100, 12);
            const stroke = points.toString("base64");
            const guideFrame = (state, fields = {}) => ({ type: guideType, route: "server", data: { scene, state, ...fields } });
            const fromBridge = (state, fields) => request("send", { message: guideFrame(state, fields) });
            const remoteFrames = [];
            remote.on("message", frame => remoteFrames.push(frame));
            const accessType = "code.collaboration.access";
            const codeAccess = waitFor(remote, "message", message => message.type === accessType, remoteFrames);
            remote.send({ type: accessType, route: "server", scopeId: 1, data: {} });
            assert.equal((await codeAccess).data.read, true);
            const followEvent = "code-together.developer-scene";
            const project = "0a".repeat(16), map = "/Game/Maps/TestMap";
            const camera = { project, scene: map, x: 3, y: 4, z: 5, qx: 0, qy: 0, qz: 0, qw: 1, viewSize: 70, orthographic: false };
            assert(joined.result.sessionData.some(([key, value]) => key === followEvent && value === "1"));
            const followReply = waitFor(remote, "message", message => message.type === followEvent, remoteFrames);
            await request("send", { message: { type: followEvent, route: "server", data: camera } });
            remote.send({ type: followEvent, route: "server", data: { project, followUser: userId } });
            assert.deepEqual((await followReply).data, camera);

            const contextPing = "code-together.context-ping", pingScene = "code-together.context-scene", sceneKey = project + ":" + map;
            const pingReply = waitFor(remote, "message", message => message.type === contextPing, remoteFrames);
            remote.send({ type: pingScene, route: "server", data: { scene: sceneKey } });
            await request("send", { message: { type: pingScene, route: "server", data: { scene: sceneKey } } });
            await request("send", { message: { type: contextPing, route: "others", data: { scene: sceneKey, x: 3, y: 4, z: 5 } } });
            assert.equal((await pingReply).sourceUserId, userId);
            const aiList = waitFor(remote, "message", frame => frame.type === aiType && frame.data.state === "workspace", remoteFrames);
            remote.send({ type: aiType, route: "server", data: { state: "list" } });
            const shared = (await aiList).data.workspace;
            assert.equal(shared.connected, true);
            assert.equal(shared.editable, false);
            assert.equal(shared.agents.length, 2);
            assert.equal(shared.token, undefined);
            const aiRejected = waitFor(remote, "message", frame => frame.type === aiType && frame.data.state === "error");
            remote.send({ type: aiType, route: "server", data: { state: "ask", agent: shared.agents[0].id, prompt: "Disabled test agent" } });
            assert.match((await aiRejected).data.reason, /off/i);
            const edited = aiLocal.workspace.agents.find(agent => agent.provider === "Codex");
            const sharedUpdate = waitFor(remote, "message", frame => frame.type === aiType &&
                frame.data.workspace?.agents.some(agent => agent.nickname === "Renamed Work"));
            await request("aiSave", { options: { ...edited, nickname: "Renamed Work" } });
            await sharedUpdate;
            let modelCalls = 0;
            let modelPrompt;
            modelServer = http.createServer((request, response) => {
                ++modelCalls;
                let body = "";
                request.on("data", chunk => body += chunk);
                request.on("end", () => {
                    modelPrompt = JSON.parse(body).messages.at(-1).content;
                    response.setHeader("Content-Type", "application/json");
                    response.end(JSON.stringify({ choices: [{ message: { content: "A session reply" } }] }));
                });
            }).listen(0, "127.0.0.1");
            await once(modelServer, "listening");
            const mockAgent = waitFor(remote, "message", frame => frame.type === aiType &&
                frame.data.workspace?.agents.some(agent => agent.nickname === "Shared Mock" && agent.ready));
            await request("aiSave", { options: { nickname: "Shared Mock", provider: "Compatible API", mode: "on-request",
                model: "test-model", endpoint: "http://127.0.0.1:" + modelServer.address().port + "/v1/chat/completions" } });
            const mockId = (await mockAgent).data.workspace.agents.find(agent => agent.nickname === "Shared Mock").id;
            const correlation = "81".repeat(16);
            await unity.send({ type: aiType, route: "server", data: { state: "ask", request: correlation, agent: mockId, prompt: "Is the agent shared?" } });
            const sharedReply = await expectUnity(frame => frame.message?.type === aiType && frame.message.data.request === correlation);
            assert.equal(sharedReply.message.data.reply, "A session reply");
            assert.match(modelPrompt, /"adapter":"unity"/);
            assert.match(modelPrompt, /"session":"Unreal test"/);
            assert.ok(!remoteFrames.some(frame => frame.data?.request === correlation));
            assert.equal(modelCalls, 1);
            const unshared = waitFor(remote, "message", frame => frame.type === aiType && frame.data.workspace?.connected === false);
            await request("aiShare", { options: { enabled: false } });
            await unshared;
            await request("aiImportUnity", { options: { profiles: [{ model: "Codex", nickname: "Unity Cody", mode: "off", allowEdits: true }] } });
            const importedWorkspace = (await expect(frame => frame.type === "aiWorkspace" &&
                frame.workspace.agents.some(agent => agent.nickname === "Unity Cody"))).workspace;
            const unityCody = importedWorkspace.agents.find(agent => agent.nickname === "Unity Cody");
            assert.equal(unityCody.mode, "off");
            assert.equal(unityCody.allowEdits, false);
            assert.equal(importedWorkspace.canConfigureProviders, true);
            async function remoteGuide(state, predicate = () => true, from = 0) {
                return waitFor(remote, "message", frame => frame.type === guideType && frame.data.state === state && predicate(frame.data), remoteFrames.slice(from));
            }
            await fromBridge("location", { map: "TestMap" });
            await expect(frame => frame.message?.type === guideType && frame.message.data.state === "replay");
            remote.send(guideFrame("location", { scene: otherScene }));
            await remoteGuide("replay", data => data.scene === otherScene);
            const otherScenePing = remoteFrames.length;
            await fromBridge("ping", { x: 1, y: 2, z: 3 });
            await fromBridge("edit", { removed: [], added: [{ id: guideId, points: stroke }] });
            const syncMarker = remoteFrames.length;
            remote.send(guideFrame("location"));
            await remoteGuide("replay", data => data.scene === scene, syncMarker);
            await remoteGuide("activity", data => data.activity.some(item => item.map === "TestMap" && item.userId === userId), syncMarker);
            const actor = { id: "ef".repeat(16), transform: [100, -200, 300, 45, 90, 0, 1, 2, 3], label: "Synced cube",
                hidden: true, mesh: "/Engine/BasicShapes/Cube.Cube" };
            const syncAuthority = await expect(frame => frame.message?.type === guideType && frame.message.data.state === "sync.status" && frame.message.data.scene === scene);
            assert.equal(syncAuthority.message.data.authority, true);
            remote.send(guideFrame("sync.publish", { revision: 0, actors: [actor] }));
            await remoteGuide("sync.rejected", data => /authority/.test(data.reason));
            await fromBridge("sync.publish", { revision: 0, actors: [actor], present: [actor.id] });
            await remoteGuide("sync.status", data => data.revision === 1 && !data.authority);
            remote.send(guideFrame("sync.pull"));
            assert.deepEqual((await remoteGuide("sync.snapshot")).data.actors, [actor]);
            await fromBridge("sync.publish", { revision: 0, actors: [actor] });
            await expect(frame => frame.message?.type === guideType && frame.message.data.state === "sync.rejected" && /changed/.test(frame.message.data.reason));
            remote.send(guideFrame("location", { scene: otherScene }));
            const isolated = await remoteGuide("sync.status", data => data.scene === otherScene);
            assert.equal(isolated.data.revision, 0);
            remote.send(guideFrame("location"));
            await remoteGuide("sync.status", data => data.scene === scene && data.revision === 1);
            const cameraPose = [10, 20, 30, 5, 15, -10];
            await fromBridge("pose", { transform: cameraPose, userId: 999, color: "#123000" });
            const pose = await remoteGuide("pose");
            assert.deepEqual(pose.data.transform, cameraPose);
            assert.equal(pose.data.userId, userId);
            const clear = remoteFrames.length;
            await fromBridge("pose.clear");
            await remoteGuide("pose.clear", data => data.userId === userId, clear);
            const off = remoteFrames.length;
            remote.send(guideFrame("sync.mode", { mode: "off" }));
            await remoteGuide("sync.status", data => data.scene === scene, off);
            const offPull = remoteFrames.length;
            remote.send(guideFrame("sync.pull"));
            remote.send(guideFrame("sync.mode", { mode: "active" }));
            await remoteGuide("sync.status", data => data.scene === scene, offPull);
            assert.equal(remoteFrames.slice(offPull).some(frame => frame.type === guideType && frame.data.state === "sync.snapshot"), false);
            assert.equal(remoteFrames.some(frame => frame.type === guideType && frame.data.state === "edit"), false);
            assert.equal(remoteFrames.slice(otherScenePing).some(frame => frame.type === guideType && frame.data.state === "ping"), false);
            const pingStart = frames.length;
            remote.send(guideFrame("ping", { x: 10, y: 20, z: 30, userId: userId, color: "#000000" }));
            const ping = await waitFor(events, "frame", frame => frame.message?.type === guideType && frame.message.data.state === "ping",
                frames.slice(pingStart));
            assert.equal(ping.message.data.x, 10);
            assert.notEqual(ping.message.data.userId, userId);
            assert.notEqual(ping.message.data.color, "#000000");
            remote.send(guideFrame("next"));
            const replayed = await remoteGuide("edit", data => data.added.some(guide => guide.id === guideId), syncMarker);
            assert.equal(replayed.data.added[0].userId, userId);
            assert.equal(replayed.data.added[0].points, stroke);
            await remoteGuide("done", data => data.scene === scene, syncMarker);

            // Verify the four directions use the same stable guide IDs on the second editor.
            for (const [remove, add] of [[guideId, pieceId], [pieceId, guideId], [guideId, pieceId], [pieceId, null], [null, pieceId]]) {
                const marker = remoteFrames.length;
                await fromBridge("edit", { removed: remove ? [remove] : [], added: add ? [{ id: add, points: stroke }] : [] });
                const edit = await remoteGuide("edit", () => true, marker);
                assert.deepEqual(edit.data.removed, remove ? [remove] : []);
                assert.deepEqual(edit.data.added.map(guide => guide.id), add ? [add] : []);
            }
            remote.send(guideFrame("edit", { removed: [pieceId], added: [] }));
            const barrier = remoteFrames.length;
            await remoteGuide("rejected", data => /belongs to another/.test(data.reason));
            remote.send(guideFrame("location"));
            await remoteGuide("replay", () => true, barrier);
            await fromBridge("location", { scene: otherScene });
            const mapSwitch = remoteFrames.length;
            await fromBridge("edit", { removed: [pieceId], added: [] });
            await remoteGuide("edit", data => data.removed.includes(pieceId), mapSwitch);
            const mapRedo = remoteFrames.length;
            await fromBridge("edit", { removed: [], added: [{ id: pieceId, points: stroke }] });
            await remoteGuide("edit", data => data.added.some(guide => guide.id === pieceId), mapRedo);
            const assigned = await expect(frame => frame.type === "roster" &&
                frame.users.some(user => user.username === "Remote" && user.color?.toUpperCase() !== "#AABBCC"));
            assert.match(assigned.users.find(user => user.username === "Remote").color, /^#[0-9a-f]{6}$/i);
            denied = new SharedClient({ url: endpoint, password: "testing", ownerApp: "godot", username: "Denied",
                profile: new LocalUserProfile(join(dir, "denied")) });
            assert.match((await waitFor(denied, "connectionError", () => true)).message, /maximum number/);

            await request("send", { message: { type: "user.profile.update", route: "server", data: { username: "Updated name", color: "#CCBBAA" } } });
            const updated = await expectUnity(frame => frame.type === "roster" && frame.users.some(user => user.color === "#CCBBAA"));
            assert.equal(updated.users[0].username, "Updated name");
            await unity.send({ type: "chat.message", route: "all", data: { text: "Hello from Unity" } });
            assert.equal((await expect(frame => frame.message?.type === "chat.message")).message.data.text, "Hello from Unity");
            await request("hostSettings", { options: { name: "Renamed host", maxUsers: 3 } });
            await expectUnity(frame => frame.message?.type === "session.data.changed" && frame.message.data.value === "3");
            observer = new SharedClient({ url: endpoint, password: "testing", ownerApp: "unreal", username: "Late Unreal",
                profile: new LocalUserProfile(join(dir, "observer")) });
            await waitFor(observer, "joined", () => true);
            const observerReplay = waitFor(observer, "message", frame => frame.type === guideType && frame.data.state === "replay");
            observer.send(guideFrame("location"));
            await observerReplay;
            const retained = waitFor(observer, "message", frame => frame.type === guideType && frame.data.state === "edit");
            observer.send(guideFrame("next"));
            assert.deepEqual((await retained).data.added.map(guide => guide.id), [pieceId]);
            const lateRevision = waitFor(observer, "message", frame => frame.type === guideType && frame.data.state === "sync.snapshot");
            observer.send(guideFrame("sync.pull"));
            assert.deepEqual((await lateRevision).data.actors, [actor]);
            await new Promise(resolve => setTimeout(resolve, 510));
            remote.send(guideFrame("sync.publish", { revision: 1, actors: [], present: [] }));
            await remoteGuide("sync.status", data => data.scene === scene && data.revision === 2);
            const deletion = remoteFrames.length;
            remote.send(guideFrame("sync.pull"));
            const deletedRevision = await remoteGuide("sync.snapshot", data => data.revision === 2, deletion);
            assert.deepEqual(deletedRevision.data.removed, [actor.id]);
            assert.deepEqual(deletedRevision.data.actors, []);
            const history = await expect(frame => frame.type === "saved" && frame.lastHost?.name === "Renamed host");
            assert.deepEqual(history.lastHost, { port, name: "Renamed host", maxUsers: 3, passwordRequired: true });
            const hostedDirectory = join(envKeys.SHARED_PERSPECTIVE_PROFILE_DIR, "hosted");
            assert.deepEqual(JSON.parse(await readFile(join(hostedDirectory, history.visited[0].sessionId + ".json"), "utf8")), history.lastHost);

            const saved = await expect(frame => frame.type === "saved" && frame.visited.some(entry => entry.name === "Unreal test"));
            await request("favorite", { server: saved.visited[0], enabled: true });
            await expect(frame => frame.type === "saved" && frame.favorites.some(entry => entry.url === saved.visited[0].url));
            await unity.leave();
            await request("stopHost");
            await request("aiStop");
            await expect(frame => frame.type === "host" && frame.port === 0);
            standalone = new SharedServer({ port: 0, name: "Direct endpoint", password: "direct", mode: "standalone" });
            await standalone.ready;
            await request("join", { options: { url: "ws://127.0.0.1:" + standalone.port, password: "direct", username: "Kevin" } });
            await expect(frame => frame.type === "state" && frame.state.app === "joined" && frame.state.server?.name === "Direct endpoint");
            const visitedHost = await expect(frame => frame.type === "saved" && frame.visited.some(entry => entry.sessionId === standalone.sessionId));
            assert.equal(visitedHost.hosted[standalone.sessionId], undefined);
            // Unity writes this file shape when it manages a local host.
            await mkdir(hostedDirectory, { recursive: true });
            const unityHistory = { name: "Unity hosted", port: standalone.port, maxUsers: 8, passwordRequired: true };
            await writeFile(join(hostedDirectory, standalone.sessionId + ".json"), JSON.stringify(unityHistory));
            await request("saved");
            const imported = await expect(frame => frame.type === "saved" && frame.hosted?.[standalone.sessionId]);
            assert.deepEqual(imported.hosted[standalone.sessionId], unityHistory);
            await request("leave");
            await unity.join({ ownerApp: "unity", url: "ws://127.0.0.1:" + standalone.port, password: "direct" });
            await expect(frame => frame.type === "state" && frame.state.phase === "active" && frame.state.app === "idle" &&
                frame.state.server.name === "Direct endpoint");
            const firstStandaloneJoin = frames.findLastIndex(frame => frame.type === "joined");
            await request("join");
            await waitFor(events, "frame", frame => frame.type === "joined", frames.slice(firstStandaloneJoin + 1));
            const leaving = frames.length;
            await request("leave");
            await waitFor(events, "frame", frame => frame.type === "state" && frame.state.phase === "idle", frames.slice(leaving));
            await standalone.close();
            standalone = undefined;
            const rehosting = frames.length;
            await request("host", { options: { ...unityHistory, username: "Kevin", password: "new-password" } });
            const rehost = await waitFor(events, "frame", frame => frame.type === "host" && frame.name === unityHistory.name, frames.slice(rehosting));
            assert.equal(rehost.port, unityHistory.port);
            assert.equal(rehost.maxUsers, unityHistory.maxUsers);
            assert.equal(rehost.passwordRequired, true);
            await waitFor(events, "frame", frame => frame.type === "state" && frame.state.app === "joined" &&
                frame.state.server?.sessionId === rehost.sessionId, frames.slice(rehosting));
            await request("stopHost");
        } finally {
            if (modelServer?.listening) {
                modelServer.closeAllConnections();
                await new Promise(resolve => modelServer.close(resolve));
            }
            if (settingsPipe?.listening)
                await new Promise(resolve => settingsPipe.close(resolve));
            await companionHost?.close();
            observer?.disconnectNow();
            denied?.disconnectNow();
            remote?.disconnectNow();
            unity?.close();
            if (child && child.exitCode === null) {
                const closed = once(child, "exit");
                child.stdin.end();
                const timeout = setTimeout(() => child.kill(), 3000);
                try { await closed; } finally { clearTimeout(timeout); }
            }
            if (ipc?.listening)
                await new Promise(resolve => ipc.close(resolve));
            await standalone?.close();
            for (const [key, value] of Object.entries(original)) {
                if (value === undefined) delete process.env[key];
                else process.env[key] = value;
            }
            await rm(dir, { recursive: true, force: true, maxRetries: 3 });
        }
    });
