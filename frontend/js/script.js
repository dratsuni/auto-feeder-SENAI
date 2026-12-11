"use strict";

const { applicationContext, connectRealtimeDatabase, subscribeToContext, writeToDatabase, updateDatabase } = window.comedouroContext;

const HORIZON_DAYS = 30;
const INTERVALO_MINIMO_MS = 30 * 60 * 1000;
const TEMPO_ABERTURA_MS = 5000; // tempo até liberar_racao voltar para false após "Abrir comporta"
const diasSemana = [
    ["domingo", "Domingo"], ["segunda", "Segunda-feira"], ["terca", "Terça-feira"],
    ["quarta", "Quarta-feira"], ["quinta", "Quinta-feira"], ["sexta", "Sexta-feira"],
    ["sabado", "Sábado"]
];

const form = document.querySelector("#form-agendamento");
const modal = document.querySelector("#modal-agendamento");
const modalTitulo = document.querySelector("#titulo-modal-agendamento");
const submitForm = form.querySelector('button[type="submit"]');
const modalAdiar = document.querySelector("#modal-adiar");
const formAdiar = document.querySelector("#form-adiar");
const tipoAgendamento = document.querySelector("#tipo-agendamento");
const selecaoDias = document.querySelector("#selecao-dias");
const selecaoData = document.querySelector("#selecao-data");
const dataLiberacao = document.querySelector("#data-liberacao");
const quantidadeRacao = document.querySelector("#quantidade-racao");
const listaAgendamentos = document.querySelector("#lista-agendamentos");
const proximaLiberacao = document.querySelector("#proxima-liberacao");
const estadoComedouro = document.querySelector("#estado-comedouro");
const ultimaInteracao = document.querySelector("#ultima-interacao");
const registroAtividade = document.querySelector("#registro-atividade");
const historicoVazio = document.querySelector("#historico-vazio");
const exibirInteracoes = document.querySelector("#exibir-interacoes");
const alertaRacao = document.querySelector("#alerta-racao");
const saldoAposLiberacao = document.querySelector("#saldo-apos-liberacao");
const referenciaVasilha = document.querySelector("#referencia-vasilha");
const referenciaTotal = document.querySelector("#referencia-total");
const adiarUnico = document.querySelector("#adiar-unico");
const adiarRecorrente = document.querySelector("#adiar-recorrente");
const camposTempoAdiar = document.querySelector("#campos-tempo-adiar");
const avisoConflitoAdiar = document.querySelector("#aviso-conflito-adiar");

let agendamentos = []; 
let idEmEdicao = null;
let adiamentoAtual = null;

const TODOS_OS_DIAS = diasSemana.map(([chave]) => chave);

function montarAgendamentos(contexto) {
    const anteriores = new Map(agendamentos.map((item) => [item.id, item]));
    const lista = [];
    const adicionar = (porcoes, pausado) => {
        for (const [horario, quantidade] of Object.entries(porcoes || {})) {
            const anterior = anteriores.get(horario);
            lista.push({
                id: horario,
                tipo: "semanal",
                horario,
                quantidade: Number(quantidade),
                dias: TODOS_OS_DIAS,
                data: "",
                pausado,
                adiadaAte: anterior?.adiadaAte ?? null,
                pularOcorrenciaEm: anterior?.pularOcorrenciaEm ?? null
            });
        }
    };
    adicionar(contexto.dailyPortions, false);
    adicionar(contexto.pausedPortions, true);
    return lista;
}

function salvarAgendamentos() {
    const ativas = {};
    const pausadas = {};
    for (const item of agendamentos) {
        (item.pausado ? pausadas : ativas)[item.horario] = Number(item.quantidade);
    }
    updateDatabase({ porcoes_diarias: ativas, porcoes_pausadas: pausadas }).catch((erro) => {
        registrarAtividade(`Não foi possível enviar os agendamentos ao Realtime Database: ${erro.message}`);
        agendamentos = montarAgendamentos(applicationContext);
        renderizarAgendamentos();
    });
}

function quantidadeTotalDisponivel() {
    const { reservoirGrams, bowlGrams } = applicationContext;
    if (reservoirGrams === null || bowlGrams === null) return null;
    return reservoirGrams + bowlGrams;
}

function escaparData(data) {
    const [ano, mes, dia] = data.split("-").map(Number);
    return new Date(ano, mes - 1, dia);
}

function formatarData(data) {
    return escaparData(data).toLocaleDateString("pt-BR");
}

function gerarOcorrencias(agendamento, inicio = new Date(), horizonteDias = HORIZON_DAYS) {
    if (agendamento.pausado) return [];
    const agora = new Date(inicio);
    const limite = new Date(agora);
    limite.setDate(limite.getDate() + horizonteDias);
    const ocorrencias = [];

    if (agendamento.tipo === "unico") {
        const data = escaparData(agendamento.data);
        const [hora, minuto] = agendamento.horario.split(":").map(Number);
        data.setHours(hora, minuto, 0, 0);
        const ocorrencia = data;
        if (ocorrencia >= agora && ocorrencia <= limite) ocorrencias.push(ocorrencia);
        return ocorrencias;
    }

    const dias = new Set(agendamento.dias || []);
    for (let deslocamento = 0; deslocamento <= horizonteDias; deslocamento += 1) {
        const data = new Date(agora);
        data.setDate(agora.getDate() + deslocamento);
        if (![...dias].includes(diasSemana[data.getDay()][0])) continue;
        const [hora, minuto] = agendamento.horario.split(":").map(Number);
        data.setHours(hora, minuto, 0, 0);
        if (data < agora || data > limite) continue;
        if (agendamento.pularOcorrenciaEm && Math.abs(data.getTime() - new Date(agendamento.pularOcorrenciaEm).getTime()) < 60000) continue;
        ocorrencias.push(data);
    }

    const adiada = agendamento.adiadaAte ? new Date(agendamento.adiadaAte) : null;
    if (adiada && adiada > agora && adiada <= limite) {
        if (ocorrencias.length) ocorrencias.shift();
        ocorrencias.push(adiada);
    }

    return ocorrencias.sort((a, b) => a - b);
}

function calcularProjecao() {
    const estoqueAtual = quantidadeTotalDisponivel();
    if (estoqueAtual === null) return { estoqueAtual: null, saldoFinal: null, situacao: new Map() };

    const situacao = new Map(agendamentos.map((item) => [item.id, item.pausado ? "pausado" : "suficiente"]));
    const eventos = agendamentos.flatMap((item) => gerarOcorrencias(item).map((data) => ({
        id: item.id,
        quantidade: Number(item.quantidade),
        data
    })));
    eventos.sort((a, b) => a.data - b.data);

    let saldo = estoqueAtual;
    for (const evento of eventos) {
        if (saldo < evento.quantidade) situacao.set(evento.id, "insuficiente");
        saldo = Math.max(0, saldo - evento.quantidade);
    }
    for (const agendamento of agendamentos) {
        if (situacao.get(agendamento.id) === "suficiente" && gerarOcorrencias(agendamento).length === 0) {
            situacao.set(agendamento.id, "fora-do-periodo");
        }
    }

    return { estoqueAtual, saldoFinal: saldo, situacao, eventos };
}

function proximaOcorrencia(agendamento) {
    return gerarOcorrencias(agendamento, new Date(), 3650)[0] || null;
}

function criarCelula(texto) {
    const celula = document.createElement("td");
    celula.textContent = texto;
    return celula;
}

function renderizarAgendamentos() {
    listaAgendamentos.replaceChildren();
    const projecao = calcularProjecao();

    if (agendamentos.length === 0) {
        const linha = document.createElement("tr");
        const celula = criarCelula("Nenhuma liberação programada.");
        celula.colSpan = 7;
        linha.append(celula);
        listaAgendamentos.append(linha);
        proximaLiberacao.textContent = "Nenhuma abertura programada";
        atualizarAvisoEstoque(projecao);
        atualizarPreviaQuantidade();
        return;
    }

    const ordenados = [...agendamentos].sort((a, b) => {
        const proximaA = proximaOcorrencia(a)?.getTime() ?? Infinity;
        const proximaB = proximaOcorrencia(b)?.getTime() ?? Infinity;
        return proximaA - proximaB;
    });

    for (const agendamento of ordenados) {
        const linha = document.createElement("tr");
        const quando = agendamento.tipo === "semanal"
            ? (agendamento.dias || []).map((dia) => diasSemana.find(([chave]) => chave === dia)?.[1] || dia).join(", ")
            : formatarData(agendamento.data);
        linha.append(
            criarCelula(agendamento.horario),
            criarCelula(quando),
            criarCelula(`${agendamento.quantidade} g`),
            criarCelula(agendamento.tipo === "semanal" ? "Semanal" : "Uma vez")
        );

        const celulaProxima = document.createElement("td");
        const ocorrencia = proximaOcorrencia(agendamento);
        if (!ocorrencia) {
            celulaProxima.textContent = agendamento.pausado ? "Agendamento pausado" : "Sem próxima ocorrência";
        } else {
            const data = document.createElement("span");
            data.textContent = ocorrencia.toLocaleString("pt-BR", { dateStyle: "short", timeStyle: "short" });
            celulaProxima.append(data);
            if (applicationContext.bowlGrams !== null && applicationContext.bowlGrams >= Number(agendamento.quantidade)) {
                const aviso = document.createElement("p");
                aviso.className = "bowl-ready";
                aviso.textContent = `Já há ${applicationContext.bowlGrams} g na vasilha; não precisa liberar agora.`;
                const adiar = document.createElement("button");
                adiar.type = "button";
                adiar.textContent = "Adiar";
                adiar.setAttribute("aria-label", `Escolher como adiar a abertura das ${agendamento.horario}`);
                adiar.addEventListener("click", () => abrirModalAdiar(agendamento, ocorrencia));
                celulaProxima.append(aviso, adiar);
            }
        }
        linha.append(celulaProxima);

        const celulaSuficiencia = document.createElement("td");
        const status = agendamento.pausado
            ? "pausado"
            : applicationContext.reservoirGrams === null || applicationContext.bowlGrams === null
                ? "sem-dados"
                : projecao.situacao.get(agendamento.id);
        const rotulos = {
            suficiente: "Suficiente",
            insuficiente: "Insuficiente",
            "fora-do-periodo": "Fora dos próximos 30 dias",
            pausado: "Pausado",
            "sem-dados": "Aguardando dados"
        };
        celulaSuficiencia.textContent = rotulos[status] || "Aguardando dados";
        celulaSuficiencia.className = `stock-${status}`;
        linha.append(celulaSuficiencia);

        const celulaAcao = document.createElement("td");
        const editar = document.createElement("button");
        editar.type = "button";
        editar.textContent = "Editar";
        editar.addEventListener("click", () => abrirModal(agendamento));
        const remover = document.createElement("button");
        remover.type = "button";
        remover.textContent = "Remover";
        remover.addEventListener("click", () => {
            agendamentos = agendamentos.filter((item) => item.id !== agendamento.id);
            salvarAgendamentos();
            renderizarAgendamentos();
            registrarAtividade(`Agendamento das ${agendamento.horario} removido.`);
        });
        celulaAcao.append(editar);
        if (agendamento.tipo === "semanal") {
            const pausar = document.createElement("button");
            pausar.type = "button";
            pausar.textContent = agendamento.pausado ? "Retomar" : "Pausar";
            pausar.addEventListener("click", () => {
                const pausarAgora = !agendamento.pausado;
                if (!pausarAgora) {
                    const conflito = validarNovoAgendamento({ ...agendamento, pausado: false }, agendamento.id);
                    if (conflito) {
                        alert(`Não é possível retomar este agendamento. ${conflito}`);
                        return;
                    }
                }
                agendamento.pausado = pausarAgora;
                salvarAgendamentos();
                renderizarAgendamentos();
                registrarAtividade(`Agendamento recorrente ${agendamento.pausado ? "pausado" : "retomado"}.`);
            });
            celulaAcao.append(pausar);
        }
        celulaAcao.append(remover);
        linha.append(celulaAcao);
        listaAgendamentos.append(linha);
    }

    const proximos = agendamentos.map((item) => ({ agendamento: item, data: proximaOcorrencia(item) }))
        .filter((item) => item.data).sort((a, b) => a.data - b.data);
    if (proximos.length) {
        const proximo = proximos[0];
        const quando = proximo.data.toLocaleString("pt-BR", { dateStyle: "short", timeStyle: "short" });
        const jaTemRacao = applicationContext.bowlGrams !== null &&
            applicationContext.bowlGrams >= Number(proximo.agendamento.quantidade);
        proximaLiberacao.textContent = jaTemRacao
            ? `${quando} — já há ração suficiente na vasilha; você pode adiar.`
            : quando;
    } else {
        proximaLiberacao.textContent = "Nenhuma abertura programada";
    }
    atualizarAvisoEstoque(projecao);
    atualizarPreviaQuantidade();
}

function atualizarAvisoEstoque(projecao = calcularProjecao()) {
    if (projecao.estoqueAtual === null) {
        alertaRacao.textContent = "Aguardando quantidade de ração do Realtime Database para calcular a suficiência.";
        alertaRacao.className = "stock-alert stock-unknown";
        return;
    }
    const insuficientes = [...projecao.situacao.values()].filter((status) => status === "insuficiente").length;
    if (insuficientes > 0) {
        alertaRacao.textContent = `Atenção: a ração atual não será suficiente para ${insuficientes} agendamento(s) nos próximos ${HORIZON_DAYS} dias. Saldo estimado ao final: ${projecao.saldoFinal} g.`;
        alertaRacao.className = "stock-alert stock-insufficient";
    } else if (agendamentos.length > 0) {
        alertaRacao.textContent = `Estoque atual: ${projecao.estoqueAtual} g. Saldo estimado após as liberações dos próximos ${HORIZON_DAYS} dias: ${projecao.saldoFinal} g.`;
        alertaRacao.className = "stock-alert stock-sufficient";
    } else {
        alertaRacao.textContent = `Estoque total atual: ${projecao.estoqueAtual} g. Não há liberações programadas.`;
        alertaRacao.className = "stock-alert stock-sufficient";
    }
}

function atualizarPreviaQuantidade() {
    const estoque = quantidadeTotalDisponivel();
    const quantidade = Number(quantidadeRacao.value);
    if (applicationContext.bowlGrams === null) referenciaVasilha.textContent = "Aguardando dados do ESP32";
    else referenciaVasilha.textContent = `${applicationContext.bowlGrams} g`;
    referenciaTotal.textContent = estoque === null ? "Aguardando dados do ESP32" : `${estoque} g`;

    if (!quantidadeRacao.value || !Number.isFinite(quantidade) || quantidade <= 0) {
        saldoAposLiberacao.textContent = "Informe a quantidade para calcular o saldo estimado.";
        saldoAposLiberacao.className = "stock-alert";
    } else if (estoque === null) {
        saldoAposLiberacao.textContent = "Aguardando o estoque do Realtime Database para calcular o saldo.";
        saldoAposLiberacao.className = "stock-alert stock-unknown";
    } else {
        const saldo = estoque - quantidade;
        saldoAposLiberacao.textContent = saldo < 0
            ? `Atenção: faltariam ${Math.abs(saldo)} g. O saldo ficaria em ${saldo} g.`
            : `Saldo estimado depois desta liberação: ${saldo} g.`;
        saldoAposLiberacao.className = `stock-alert ${saldo < 0 ? "stock-insufficient" : "stock-sufficient"}`;
    }
}

function abrirModal(agendamento = null) {
    form.reset();
    idEmEdicao = agendamento?.id || null;
    if (agendamento) {
        modalTitulo.textContent = "Editar agendamento";
        submitForm.textContent = "Salvar alterações";
        tipoAgendamento.value = agendamento.tipo;
        document.querySelector("#horario-liberacao").value = agendamento.horario;
        quantidadeRacao.value = agendamento.quantidade;
        dataLiberacao.value = agendamento.data || "";
        form.querySelectorAll('input[name="dias"]').forEach((campo) => {
            campo.checked = (agendamento.dias || []).includes(campo.value);
        });
    } else {
        modalTitulo.textContent = "Adicionar agendamento";
        submitForm.textContent = "Adicionar liberação";
    }
    atualizarTipoAgendamento();
    atualizarPreviaQuantidade();
    modal.showModal();
}

function dataHoraLocal(data) {
    const compensacaoFuso = data.getTimezoneOffset() * 60000;
    return new Date(data.getTime() - compensacaoFuso).toISOString().slice(0, 16);
}

function abrirModalAdiar(agendamento, ocorrencia) {
    adiamentoAtual = { id: agendamento.id, ocorrencia };
    const eUnico = agendamento.tipo === "unico";
    adiarUnico.hidden = !eUnico;
    adiarRecorrente.hidden = eUnico;
    document.querySelector("#detalhe-liberacao-adiar").textContent =
        `Liberação prevista para ${ocorrencia.toLocaleString("pt-BR")}.`;
    if (eUnico) document.querySelector("#nova-data-hora").value = dataHoraLocal(ocorrencia);
    formAdiar.reset();
    if (eUnico) document.querySelector("#nova-data-hora").value = dataHoraLocal(ocorrencia);
    atualizarModoAdiamento();
    modalAdiar.showModal();
}

function atualizarModoAdiamento() {
    const modoTempo = formAdiar.querySelector('input[name="modo-adiar"][value="tempo"]').checked;
    camposTempoAdiar.hidden = !modoTempo;
    document.querySelector("#quantidade-tempo-adiar").required = modoTempo && !adiarRecorrente.hidden;
    document.querySelector("#nova-data-hora").required = !adiarUnico.hidden;
    atualizarAvisoAdiamento();
}

function verificarPropostaAdiamento() {
    const agendamento = agendamentos.find((item) => item.id === adiamentoAtual?.id);
    if (!agendamento) return { valido: false, mensagem: "Selecione uma liberação para adiar." };
    if (agendamento.tipo === "unico") {
        const valor = document.querySelector("#nova-data-hora").value;
        const data = new Date(valor);
        if (!valor || data <= new Date()) return { valido: false, mensagem: "Escolha uma nova data e horário futuros." };
        const conflito = encontrarConflitoNoHorario(data, agendamento.id);
        return conflito
            ? { valido: false, conflito, mensagem: `Tempo inválido: ficaria a ${formatarIntervalo(conflito.intervalo)} da próxima liberação (${conflito.data.toLocaleString("pt-BR")}). O intervalo mínimo permitido é 30 minutos.` }
            : { valido: true, mensagem: `Adiamento válido para ${data.toLocaleString("pt-BR")}.` };
    }

    const modo = formAdiar.querySelector('input[name="modo-adiar"]:checked').value;
    if (modo === "proxima") {
        return { valido: true, mensagem: "A ocorrência atual será pulada; a liberação ficará para a próxima ocorrência programada." };
    }
    const quantidadeTempo = Number(document.querySelector("#quantidade-tempo-adiar").value);
    const unidade = document.querySelector("#unidade-tempo-adiar").value;
    const multiplicadores = { minutos: 60000, horas: 3600000, dias: 86400000 };
    if (!Number.isFinite(quantidadeTempo) || quantidadeTempo <= 0) {
        return { valido: false, mensagem: "Informe um tempo de adiamento válido." };
    }
    const data = new Date(adiamentoAtual.ocorrencia.getTime() + quantidadeTempo * multiplicadores[unidade]);
    const conflito = encontrarConflitoNoHorario(data, null, {
        id: agendamento.id,
        data: adiamentoAtual.ocorrencia
    });
    return conflito
        ? { valido: false, conflito, mensagem: `Tempo inválido: a liberação adiada ficaria a ${formatarIntervalo(conflito.intervalo)} da próxima liberação (${conflito.data.toLocaleString("pt-BR")}). O intervalo mínimo permitido é 30 minutos.` }
        : { valido: true, data, mensagem: `Adiamento válido para ${data.toLocaleString("pt-BR")}.` };
}

function atualizarAvisoAdiamento() {
    if (!adiamentoAtual) return;
    const resultado = verificarPropostaAdiamento();
    avisoConflitoAdiar.textContent = resultado.mensagem;
    avisoConflitoAdiar.className = `stock-alert ${resultado.valido ? "stock-sufficient" : "stock-insufficient"}`;
}

function confirmarAdiamento(evento) {
    evento.preventDefault();
    const agendamento = agendamentos.find((item) => item.id === adiamentoAtual?.id);
    if (!agendamento) return;
    const proposta = verificarPropostaAdiamento();
    if (!proposta.valido) {
        alert(proposta.mensagem);
        return;
    }

    if (agendamento.tipo === "unico") {
        const novaData = document.querySelector("#nova-data-hora").value;
        const data = new Date(novaData);
        const [dia, hora] = novaData.split("T");
        agendamento.data = dia;
        agendamento.horario = hora;
        registrarAtividade(`Liberação única adiada para ${data.toLocaleString("pt-BR")}.`);
    } else {
        const modo = formAdiar.querySelector('input[name="modo-adiar"]:checked').value;
        if (modo === "proxima") {
            agendamento.pularOcorrenciaEm = adiamentoAtual.ocorrencia.toISOString();
            agendamento.adiadaAte = null;
            registrarAtividade(`Próxima liberação das ${agendamento.horario} adiada para a ocorrência seguinte.`);
        } else {
            const quantidadeTempo = Number(document.querySelector("#quantidade-tempo-adiar").value);
            const unidade = document.querySelector("#unidade-tempo-adiar").value;
            const multiplicadores = { minutos: 60000, horas: 3600000, dias: 86400000 };
            const novaData = new Date(adiamentoAtual.ocorrencia.getTime() + quantidadeTempo * multiplicadores[unidade]);
            agendamento.adiadaAte = novaData.toISOString();
            agendamento.pularOcorrenciaEm = null;
            registrarAtividade(`Liberação recorrente adiada para ${novaData.toLocaleString("pt-BR")}.`);
        }
    }

    salvarAgendamentos();
    renderizarAgendamentos();
    adiamentoAtual = null;
    modalAdiar.close();
}

function registrarAtividade(mensagem) {
    const agora = new Date();
    const item = document.createElement("li");
    const horario = agora.toLocaleString("pt-BR");
    item.textContent = `${horario} — ${mensagem}`;
    registroAtividade.prepend(item);
    historicoVazio.hidden = true;
    ultimaInteracao.dateTime = agora.toISOString();
    ultimaInteracao.textContent = horario;
    registroAtividade.hidden = !exibirInteracoes.checked;
}

function atualizarTipoAgendamento() {
    const semanal = tipoAgendamento.value === "semanal";
    selecaoDias.hidden = !semanal;
    selecaoData.hidden = semanal;
    dataLiberacao.required = !semanal;
}

function renderizarContexto(contexto) {
    const conexao = document.querySelector("#estado-conexao");
    conexao.textContent = contexto.connected ? "Conectado ao Realtime Database" :
        (contexto.error ? "Erro ao conectar ao Realtime Database" :
            contexto.configured ? "Sem conexão com o Realtime Database" : "Configure firebase-config.js");
    const atualizado = document.querySelector("#ultima-atualizacao");
    if (contexto.updatedAt) {
        atualizado.dateTime = contexto.updatedAt.toISOString();
        atualizado.textContent = contexto.updatedAt.toLocaleString("pt-BR");
    } else {
        atualizado.textContent = "--";
    }

    const percentual = document.querySelector("#nivel-reservatorio");
    percentual.textContent = contexto.reservoirPercent === null ? "--" : `${contexto.reservoirPercent}%`;
    percentual.value = contexto.reservoirPercent ?? "";
    const gramasReservatorio = document.querySelector("#racao-reservatorio");
    gramasReservatorio.textContent = contexto.reservoirGrams === null ? "-- g" : `${contexto.reservoirGrams} g`;
    gramasReservatorio.value = contexto.reservoirGrams ?? "";
    const gramasVasilha = document.querySelector("#peso-vasilha");
    gramasVasilha.textContent = contexto.bowlGrams === null ? "-- g" : `${contexto.bowlGrams} g`;
    gramasVasilha.value = contexto.bowlGrams ?? "";
    if (contexto.deviceState) estadoComedouro.textContent = contexto.deviceState;

    if (contexto.lastInteraction) {
        const data = typeof contexto.lastInteraction === "number"
            ? new Date(contexto.lastInteraction < 1e12 ? contexto.lastInteraction * 1000 : contexto.lastInteraction)
            : new Date(contexto.lastInteraction);
        if (!Number.isNaN(data.getTime())) {
            ultimaInteracao.dateTime = data.toISOString();
            ultimaInteracao.textContent = data.toLocaleString("pt-BR");
        }
    }
    if (contexto.dailyPortions !== null) agendamentos = montarAgendamentos(contexto);
    renderizarAgendamentos();
}

function dataHoraAgendamento(agendamento) {
    const data = escaparData(agendamento.data);
    const [hora, minuto] = agendamento.horario.split(":").map(Number);
    data.setHours(hora, minuto, 0, 0);
    return data;
}

function ocorrenciasEntre(agendamento, inicio, fim, ignorar = null) {
    if (agendamento.pausado) return [];
    if (agendamento.tipo === "unico") {
        const data = dataHoraAgendamento(agendamento);
        return data >= inicio && data <= fim ? [data] : [];
    }

    const ocorrencias = [];
    const cursor = new Date(inicio);
    cursor.setHours(0, 0, 0, 0);
    const ultimoDia = new Date(fim);
    ultimoDia.setHours(23, 59, 59, 999);
    const dias = new Set(agendamento.dias || []);
    while (cursor <= ultimoDia) {
        if (dias.has(diasSemana[cursor.getDay()][0])) {
            const data = new Date(cursor);
            const [hora, minuto] = agendamento.horario.split(":").map(Number);
            data.setHours(hora, minuto, 0, 0);
            const ehOcorrenciaIgnorada = ignorar && ignorar.id === agendamento.id &&
                Math.abs(data.getTime() - ignorar.data.getTime()) < 60000;
            const ehOcorrenciaPulada = agendamento.pularOcorrenciaEm &&
                Math.abs(data.getTime() - new Date(agendamento.pularOcorrenciaEm).getTime()) < 60000;
            if (data >= inicio && data <= fim && !ehOcorrenciaIgnorada && !ehOcorrenciaPulada) ocorrencias.push(data);
        }
        cursor.setDate(cursor.getDate() + 1);
    }
    const adiada = agendamento.adiadaAte ? new Date(agendamento.adiadaAte) : null;
    if (adiada && adiada >= inicio && adiada <= fim) {
        const indiceRegular = ocorrencias.findIndex((data) => data >= new Date());
        if (indiceRegular >= 0) ocorrencias.splice(indiceRegular, 1);
        ocorrencias.push(adiada);
    }
    return ocorrencias;
}

function formatarIntervalo(milisegundos) {
    const minutosTotais = Math.floor(milisegundos / 60000);
    const horas = Math.floor(minutosTotais / 60);
    const minutos = minutosTotais % 60;
    const segundos = Math.floor((milisegundos % 60000) / 1000);
    if (horas > 0) return `${horas} h ${minutos} min`;
    if (minutos > 0) return `${minutos} min ${segundos} s`;
    return `${segundos} s`;
}

function encontrarConflitoNoHorario(dataHora, excluirId = null, ignorar = null) {
    const inicio = new Date(dataHora.getTime() - INTERVALO_MINIMO_MS);
    const fim = new Date(dataHora.getTime() + INTERVALO_MINIMO_MS);
    const conflitos = [];
    for (const agendamento of agendamentos) {
        if (agendamento.id === excluirId && !ignorar) continue;
        for (const outraData of ocorrenciasEntre(agendamento, inicio, fim, ignorar)) {
            const intervalo = Math.abs(dataHora.getTime() - outraData.getTime());
            if (intervalo < INTERVALO_MINIMO_MS) conflitos.push({ data: outraData, intervalo });
        }
    }
    conflitos.sort((a, b) => a.intervalo - b.intervalo);
    return conflitos[0] || null;
}

function validarNovoAgendamento(novoAgendamento, idEditado) {
    const agora = new Date();
    let eventosNovos;
    if (novoAgendamento.tipo === "unico") {
        const data = dataHoraAgendamento(novoAgendamento);
        if (data <= agora) return "Escolha uma data e horário futuros.";
        eventosNovos = [data];
    } else {
        const fim = new Date(agora);
        fim.setDate(fim.getDate() + 8);
        eventosNovos = ocorrenciasEntre(novoAgendamento, agora, fim);
        for (let i = 1; i < eventosNovos.length; i += 1) {
            const intervalo = eventosNovos[i].getTime() - eventosNovos[i - 1].getTime();
            if (intervalo < INTERVALO_MINIMO_MS) {
                return `Este agendamento cria liberações com apenas ${formatarIntervalo(intervalo)} de intervalo. O mínimo permitido é 30 minutos.`;
            }
        }
    }

    const programados = agendamentos.filter((item) => item.id !== idEditado);
    for (const data of eventosNovos) {
        const inicio = new Date(data.getTime() - INTERVALO_MINIMO_MS);
        const fim = new Date(data.getTime() + INTERVALO_MINIMO_MS);
        for (const existente of programados) {
            for (const outraData of ocorrenciasEntre(existente, inicio, fim)) {
                const intervalo = Math.abs(data.getTime() - outraData.getTime());
                if (intervalo < INTERVALO_MINIMO_MS) {
                    return `Conflito: esta liberação ficaria a ${formatarIntervalo(intervalo)} da próxima liberação (${outraData.toLocaleString("pt-BR")}). O intervalo mínimo é 30 minutos.`;
                }
            }
        }

        if (novoAgendamento.tipo === "semanal") {
            for (const existente of programados.filter((item) => item.tipo === "unico")) {
                const dataUnica = dataHoraAgendamento(existente);
                const candidatas = ocorrenciasEntre(novoAgendamento,
                    new Date(dataUnica.getTime() - INTERVALO_MINIMO_MS),
                    new Date(dataUnica.getTime() + INTERVALO_MINIMO_MS));
                for (const outraData of candidatas) {
                    const intervalo = Math.abs(dataUnica.getTime() - outraData.getTime());
                    if (intervalo < INTERVALO_MINIMO_MS) {
                        return `Conflito com uma liberação única: o intervalo seria de ${formatarIntervalo(intervalo)}. O mínimo permitido é 30 minutos.`;
                    }
                }
            }
        }
    }
    return null;
}

tipoAgendamento.addEventListener("change", atualizarTipoAgendamento);
quantidadeRacao.addEventListener("input", atualizarPreviaQuantidade);
document.querySelector("#abrir-modal-agendamento").addEventListener("click", () => abrirModal());
document.querySelector("#fechar-modal-agendamento").addEventListener("click", () => modal.close());
document.querySelector("#cancelar-agendamento").addEventListener("click", () => modal.close());
document.querySelector("#fechar-modal-adiar").addEventListener("click", () => modalAdiar.close());
document.querySelector("#cancelar-adiar").addEventListener("click", () => modalAdiar.close());
formAdiar.addEventListener("change", atualizarModoAdiamento);
formAdiar.addEventListener("input", atualizarAvisoAdiamento);
formAdiar.addEventListener("submit", confirmarAdiamento);
modal.addEventListener("close", () => {
    form.reset();
    idEmEdicao = null;
    modalTitulo.textContent = "Adicionar agendamento";
    submitForm.textContent = "Adicionar liberação";
    atualizarTipoAgendamento();
});

form.addEventListener("submit", (evento) => {
    evento.preventDefault();
    const tipo = tipoAgendamento.value;
    const dias = [...form.querySelectorAll('input[name="dias"]:checked')].map((campo) => campo.value);
    if (tipo === "semanal" && dias.length === 0) {
        alert("Selecione pelo menos um dia da semana.");
        return;
    }
    if (tipo === "unico" && !dataLiberacao.value) {
        alert("Selecione a data da liberação.");
        return;
    }

    const novoAgendamento = {
        id: idEmEdicao || `${Date.now()}-${Math.random().toString(16).slice(2)}`,
        tipo,
        horario: document.querySelector("#horario-liberacao").value,
        quantidade: Number(quantidadeRacao.value),
        dias: tipo === "semanal" ? dias : [],
        data: tipo === "unico" ? dataLiberacao.value : "",
        pausado: idEmEdicao ? Boolean(agendamentos.find((item) => item.id === idEmEdicao)?.pausado) : false,
        adiadaAte: null,
        pularOcorrenciaEm: null
    };
    const edicao = Boolean(idEmEdicao);
    const conflito = validarNovoAgendamento(novoAgendamento, idEmEdicao);
    if (conflito) {
        alert(conflito);
        return;
    }
    if (edicao) agendamentos = agendamentos.map((item) => item.id === idEmEdicao ? novoAgendamento : item);
    else agendamentos.push(novoAgendamento);

    salvarAgendamentos();
    renderizarAgendamentos();
    registrarAtividade(`Agendamento das ${novoAgendamento.horario} ${edicao ? "atualizado" : "adicionado"}.`);
    modal.close();
});

let temporizadorComporta = null;

document.querySelector("#abrir-comporta").addEventListener("click", async () => {
    try {
        await writeToDatabase("liberar_racao", true);
        registrarAtividade(`Comando para abrir a comporta enviado (liberar_racao = true); volta para false em ${TEMPO_ABERTURA_MS / 1000} s.`);
        clearTimeout(temporizadorComporta);
        temporizadorComporta = setTimeout(async () => {
            temporizadorComporta = null;
            try {
                await writeToDatabase("liberar_racao", false);
                registrarAtividade("liberar_racao voltou para false.");
            } catch (erro) {
                registrarAtividade(`Não foi possível voltar liberar_racao para false: ${erro.message}`);
            }
        }, TEMPO_ABERTURA_MS);
    } catch (erro) {
        registrarAtividade(`Não foi possível enviar o comando de abertura: ${erro.message}`);
    }
});
document.querySelector("#fechar-comporta").addEventListener("click", async () => {
    // Fechar manualmente cancela a volta automática para false.
    clearTimeout(temporizadorComporta);
    temporizadorComporta = null;
    try {
        await writeToDatabase("liberar_racao", false);
        registrarAtividade("Comando para fechar a comporta enviado (liberar_racao = false).");
    } catch (erro) {
        registrarAtividade(`Não foi possível enviar o comando de fechamento: ${erro.message}`);
    }
});
exibirInteracoes.addEventListener("change", () => {
    registroAtividade.hidden = !exibirInteracoes.checked;
    historicoVazio.hidden = !exibirInteracoes.checked || registroAtividade.children.length > 0;
});

atualizarTipoAgendamento();
renderizarAgendamentos();
subscribeToContext(renderizarContexto);
connectRealtimeDatabase();
