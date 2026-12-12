(function () {
const applicationContext = {
    connected: false,
    configured: false,
    error: null,
    reservoirPercent: null,
    reservoirGrams: null,
    bowlGrams: null,
    deviceState: null,
    dispensing: false,
    lastInteraction: null,
    dailyPortions: null,   
    pausedPortions: null,  
    updatedAt: null
};

const listeners = new Set();

let databaseApi = null;

function notifyListeners() {
    for (const listener of listeners) listener(applicationContext);
}

function numberOrNull(value) {
    if (value === null || value === undefined || value === "") return null;
    const number = Number(value);
    return Number.isFinite(number) ? number : null;
}

function booleanValue(value) {
    return value === true || value === 1 || value === "1" || String(value).toLowerCase() === "true";
}

function normalizarPorcoes(valor) {
    const resultado = {};
    if (valor && typeof valor === "object") {
        for (const [horario, gramas] of Object.entries(valor)) {
            const numero = numberOrNull(gramas);
            if (/^\d{2}:\d{2}$/.test(horario) && numero !== null) resultado[horario] = numero;
        }
    }
    return resultado;
}

function mesmoValor(a, b) {
    if (Object.is(a, b)) return true;
    return a !== null && b !== null && typeof a === "object" && typeof b === "object" &&
        JSON.stringify(a) === JSON.stringify(b);
}

function estadoParaTexto(valor) {
    if (valor === null || valor === undefined || valor === "") return null;

    let aberta = null;
    if (typeof valor === "boolean") aberta = valor;
    else if (valor === 1 || valor === "1" || String(valor).toLowerCase() === "true") aberta = true;
    else if (valor === 0 || valor === "0" || String(valor).toLowerCase() === "false") aberta = false;

    if (aberta === null) return String(valor); // já é um texto, mantém como está
    return aberta ? "Comporta aberta" : "Comporta fechada";
}

function subscribeToContext(listener) {
    listeners.add(listener);
    listener(applicationContext);
    return () => listeners.delete(listener);
}

async function writeToDatabase(caminho, valor) {
    if (!databaseApi) throw new Error("Realtime Database não conectado");
    const base = (window.databasePath || "/comedouro").replace(/\/$/, "");
    await databaseApi.set(databaseApi.ref(databaseApi.database, `${base}/${caminho}`), valor);
}

async function updateDatabase(valores) {
    if (!databaseApi) throw new Error("Realtime Database não conectado");
    const base = (window.databasePath || "/comedouro").replace(/\/$/, "");
    await databaseApi.update(databaseApi.ref(databaseApi.database, base), valores);
}

async function connectRealtimeDatabase() {
    const firebaseConfig = window.firebaseConfig;
    if (!firebaseConfig?.apiKey || firebaseConfig.apiKey.startsWith("COLOQUE_") ||
        !firebaseConfig.databaseURL || firebaseConfig.databaseURL.includes("SEU_PROJETO")) {
        applicationContext.connected = false;
        applicationContext.configured = false;
        notifyListeners();
        return;
    }

    try {
        applicationContext.configured = true;
        applicationContext.error = null;
        notifyListeners();
        const [appSdk, databaseSdk] = await Promise.all([
            import("https://www.gstatic.com/firebasejs/12.5.0/firebase-app.js"),
            import("https://www.gstatic.com/firebasejs/12.5.0/firebase-database.js")
        ]);
        const app = appSdk.initializeApp(firebaseConfig);
        const database = databaseSdk.getDatabase(app);
        databaseApi = { database, ref: databaseSdk.ref, set: databaseSdk.set, update: databaseSdk.update };
        // Uma assinatura no nó de contexto; sem timer nem leituras repetidas.
        // O atualizador externo pode gravar os campos juntos para emitir uma mudança coerente.
        databaseSdk.onValue(databaseSdk.ref(database, window.databasePath || "/comedouro"), (snapshot) => {
            const data = snapshot.val() || {};
            
            const reservoirRaw = data.reservatorio ?? data.reservoir;
            const reservoirIsObject = reservoirRaw !== null && typeof reservoirRaw === "object";
            const reservoir = reservoirIsObject ? reservoirRaw : {};
            const bowl = data.vasilha || data.bowl || {};

            let reservoirPercent = numberOrNull(
                data.nivelReservatorio ?? data.reservoirPercent ??
                (reservoirIsObject ? (reservoir.percentual ?? reservoir.percent) : reservoirRaw)
            );
            if (reservoirPercent !== null) reservoirPercent = Math.min(100, Math.max(0, reservoirPercent));

            const capacidade = numberOrNull(window.reservoirCapacityGrams);
            const gramasDoBanco = numberOrNull(
                data.racaoReservatorioGramas ?? data.reservoirGrams ?? reservoir.capacidade ?? reservoir.grams
            );
            const reservoirGrams = gramasDoBanco ??
                (reservoirPercent !== null && capacidade !== null
                    ? Math.round((reservoirPercent / 100) * capacidade)
                    : null);

            const novosValores = {
                reservoirPercent,
                reservoirGrams,
                bowlGrams: numberOrNull(data.racaoVasilhaGramas ?? data.bowlGrams ?? bowl.gramas ?? bowl.grams),
                deviceState: estadoParaTexto(data.estado ?? data.state),
                dispensing: booleanValue(data.liberar_racao),
                lastInteraction: data.ultimaInteracao ?? data.lastInteraction ?? null,
                dailyPortions: normalizarPorcoes(data.porcoes_diarias),
                pausedPortions: normalizarPorcoes(data.porcoes_pausadas)
            };
            const houveMudanca = !applicationContext.connected || applicationContext.error !== null ||
                Object.entries(novosValores).some(([chave, valor]) => !mesmoValor(applicationContext[chave], valor));

            if (!houveMudanca) return;

            applicationContext.connected = true;
            applicationContext.error = null;
            Object.assign(applicationContext, novosValores);
            applicationContext.updatedAt = new Date();
            notifyListeners();
        }, (error) => {
            applicationContext.connected = false;
            applicationContext.error = error.message;
            notifyListeners();
        });
    } catch (error) {
        applicationContext.connected = false;
        applicationContext.error = error.message;
        notifyListeners();
    }
}

window.comedouroContext = { applicationContext, subscribeToContext, connectRealtimeDatabase, writeToDatabase, updateDatabase };
})();
