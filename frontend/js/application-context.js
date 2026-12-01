// Snapshot compartilhado dos dados recebidos do Realtime Database.
// Em /comedouro, o painel espera os campos reservoirPercent, reservoirGrams,
// bowlGrams, state e lastInteraction (também aceita os nomes em português
// usados em connectRealtimeDatabase abaixo).
(function () {
const applicationContext = {
    connected: false,
    configured: false,
    error: null,
    reservoirPercent: null,
    reservoirGrams: null,
    bowlGrams: null,
    deviceState: null,
    lastInteraction: null,
    updatedAt: null
};

const listeners = new Set();

function notifyListeners() {
    for (const listener of listeners) listener(applicationContext);
}

function numberOrNull(value) {
    if (value === null || value === undefined || value === "") return null;
    const number = Number(value);
    return Number.isFinite(number) ? number : null;
}

function subscribeToContext(listener) {
    listeners.add(listener);
    listener(applicationContext);
    return () => listeners.delete(listener);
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
        // Uma assinatura no nó de contexto; sem timer nem leituras repetidas.
        // O atualizador externo pode gravar os campos juntos para emitir uma mudança coerente.
        databaseSdk.onValue(databaseSdk.ref(database, window.databasePath || "/comedouro"), (snapshot) => {
            const data = snapshot.val() || {};
            const reservoir = data.reservatorio || data.reservoir || {};
            const bowl = data.vasilha || data.bowl || {};
            const novosValores = {
                reservoirPercent: numberOrNull(data.nivelReservatorio ?? data.reservoirPercent ?? reservoir.percentual ?? reservoir.percent),
                reservoirGrams: numberOrNull(data.racaoReservatorioGramas ?? data.reservoirGrams ?? reservoir.gramas ?? reservoir.grams),
                bowlGrams: numberOrNull(data.racaoVasilhaGramas ?? data.bowlGrams ?? bowl.gramas ?? bowl.grams),
                deviceState: data.estado ?? data.state ?? null,
                lastInteraction: data.ultimaInteracao ?? data.lastInteraction ?? null
            };
            const houveMudanca = !applicationContext.connected || applicationContext.error !== null ||
                Object.entries(novosValores).some(([chave, valor]) => !Object.is(applicationContext[chave], valor));

            // Ignora snapshots que não mudaram nenhum dado consumido pela interface.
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

window.comedouroContext = { applicationContext, subscribeToContext, connectRealtimeDatabase };
})();
