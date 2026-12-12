"use strict";

const { applicationContext, connectRealtimeDatabase, subscribeToContext, writeToDatabase, updateDatabase } = window.comedouroContext;

const TEMPO_ABERTURA_MS = 5000;
const BLOQUEIO_COMPORTA_MS = 15000;
const INTERVALO_MINIMO_MS = 30 * 60 * 1000;
const CHAVE_HISTORICO = "comedouro-historico";
const LIMITE_HISTORICO = 100;
const diasSemana = [
    ["domingo", "Domingo"], ["segunda", "Segunda-feira"], ["terca", "Terça-feira"],
    ["quarta", "Quarta-feira"], ["quinta", "Quinta-feira"], ["sexta", "Sexta-feira"],
    ["sabado", "Sábado"]
];
const TODOS_OS_DIAS = diasSemana.map(([chave]) => chave);

const form = document.querySelector("#form-agendamento");
const modal = document.querySelector("#modal-agendamento");
const modalTitulo = document.querySelector("#titulo-modal-agendamento");
const botaoSalvar = document.querySelector("#salvar-agendamento");
const modalAdiar = document.querySelector("#modal-adiar");
const formAdiar = document.querySelector("#form-adiar");
const camposTempoAdiar = document.querySelector("#campos-tempo-adiar");
const avisoConflitoAdiar = document.querySelector("#aviso-conflito-adiar");
const quantidadeRacao = document.querySelector("#quantidade-racao");
const listaAgendamentos = document.querySelector("#lista-agendamentos");
const proximaLiberacao = document.querySelector("#proxima-liberacao");
const registroAtividade = document.querySelector("#registro-atividade");
const historicoVazio = document.querySelector("#historico-vazio");
const referenciaVasilha = document.querySelector("#referencia-vasilha");
const referenciaCapacidade = document.querySelector("#referencia-capacidade");
const botaoAbrirComporta = document.querySelector("#abrir-comporta");
const botaoFecharComporta = document.querySelector("#fechar-comporta");
const botaoLimparHistorico = document.querySelector("#limpar-historico");
const avisoCooldown = document.querySelector("#aviso-cooldown");
const reservatorioIlustracao = document.querySelector("#reservatorio-ilustracao");
const nivelIlustracao = document.querySelector("#nivel-ilustracao");
const dicaReservatorio = document.querySelector("#dica-reservatorio");

let historicoEmMemoria = [];
let agendamentos = [];
let horariosRecebidos = false;
let idEmEdicao = null;
let adiamentoAtual = null;
let temporizadorComporta = null;
let temporizadorBloqueioComporta = null;
let intervaloAvisoCooldown = null;
let assinaturaTabela = null;
let bloqueioAte = 0;
let liberacaoEmAndamentoAte = 0;
let temporizadorLiberacao = null;
let ultimaLiberacaoDetectada = null;
let ultimaChaveProcessada = null;
let estadoLiberacaoRemotaAnterior = false;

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
        registrarAtividade(`Não foi possível enviar os horários ao Realtime Database: ${erro.message}`);
        agendamentos = montarAgendamentos(applicationContext);
        renderizarAgendamentos();
    });
}

function criarCelula(texto) {
    const celula = document.createElement("td");
    celula.textContent = texto;
    return celula;
}

function dataLocalEm(horario, base = new Date()) {
    const [hora, minuto] = horario.split(":").map(Number);
    const data = new Date(base);
    data.setSeconds(0, 0);
    data.setHours(hora, minuto, 0, 0);
    return data;
}

function gerarOcorrencias(agendamento, inicio = new Date(), horizonteDias = 8) {
    if (agendamento.pausado) return [];
    const agora = new Date(inicio);
    const limite = new Date(agora);
    limite.setDate(limite.getDate() + horizonteDias);
    const ocorrencias = [];

    for (let dia = 0; dia <= horizonteDias; dia += 1) {
        const candidata = new Date(agora);
        candidata.setDate(agora.getDate() + dia);
        const horarioData = dataLocalEm(agendamento.horario, candidata);
        if (horarioData < agora && agora.getTime() - horarioData.getTime() > TEMPO_ABERTURA_MS) continue;
        if (horarioData > limite) continue;
        if (agendamento.pularOcorrenciaEm &&
            Math.abs(horarioData.getTime() - new Date(agendamento.pularOcorrenciaEm).getTime()) < 60000) continue;
        ocorrencias.push(horarioData);
    }

    const adiada = agendamento.adiadaAte ? new Date(agendamento.adiadaAte) : null;
    if (adiada && adiada > agora && adiada <= limite) {
        if (ocorrencias.length) ocorrencias.shift();
        ocorrencias.push(adiada);
    }
    return ocorrencias.sort((a, b) => a - b);
}

function proximaOcorrencia(agendamento) {
    return gerarOcorrencias(agendamento, new Date(), 8)[0] || null;
}

function criarBotaoIcone(tipo, rotulo, acao) {
    const icones = {
        editar: '<path d="M12 20h9"/><path d="M16.5 3.5a2.12 2.12 0 0 1 3 3L8 18l-4 1 1-4Z"/>',
        pausar: '<path d="M8 5v14"/><path d="M16 5v14"/>',
        retomar: '<path d="m7 4 13 8-13 8z"/>',
        remover: '<path d="M3 6h18"/><path d="M8 6V4h8v2"/><path d="m19 6-1 14H6L5 6"/><path d="M10 11v5M14 11v5"/>'
    };
    const botao = document.createElement("button");
    botao.type = "button";
    botao.className = "icon-button";
    botao.setAttribute("aria-label", rotulo);
    botao.title = rotulo;
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    svg.setAttribute("aria-hidden", "true");
    svg.setAttribute("fill", "none");
    svg.setAttribute("stroke", "currentColor");
    svg.setAttribute("stroke-width", "2");
    svg.setAttribute("stroke-linecap", "round");
    svg.setAttribute("stroke-linejoin", "round");
    const wrapper = document.createElementNS("http://www.w3.org/2000/svg", "g");
    wrapper.innerHTML = icones[tipo];
    svg.append(wrapper);
    botao.append(svg);
    botao.addEventListener("click", acao);
    return botao;
}

function minutosDoDia(horario) {
    const [hora, minuto] = horario.split(":").map(Number);
    return hora * 60 + minuto;
}

function validarIntervalo(horario, idIgnorado = null) {
    const novoMinuto = minutosDoDia(horario);
    for (const item of agendamentos) {
        if (item.id === idIgnorado) continue;
        const diferenca = Math.abs(novoMinuto - minutosDoDia(item.horario));
        const intervaloCircular = Math.min(diferenca, 1440 - diferenca);
        if (intervaloCircular < INTERVALO_MINIMO_MS / 60000) {
            return `Este horário fica a menos de 30 minutos da liberação das ${item.horario}. O intervalo mínimo é 30 minutos.`;
        }
    }
    return null;
}

function calcularAssinaturaTabela() {
    return agendamentos
        .map((item) => `${item.id}|${item.pausado}|${proximaOcorrencia(item)?.getTime() ?? ""}`)
        .join(";");
}

function renderizarAgendamentos() {
    assinaturaTabela = calcularAssinaturaTabela();
    listaAgendamentos.replaceChildren();
    if (!horariosRecebidos) {
        const linha = document.createElement("tr");
        const mensagem = criarCelula("Aguardando horários programados…");
        mensagem.colSpan = 4;
        linha.append(mensagem);
        listaAgendamentos.append(linha);
        atualizarContagem();
        return;
    }
    const ordenados = [...agendamentos].sort((a, b) => {
        if (a.pausado !== b.pausado) return a.pausado ? 1 : -1;
        return (proximaOcorrencia(a)?.getTime() ?? Infinity) - (proximaOcorrencia(b)?.getTime() ?? Infinity);
    });

    if (ordenados.length === 0) {
        const linha = document.createElement("tr");
        const mensagem = criarCelula("Não há liberações programadas.");
        mensagem.colSpan = 4;
        linha.append(mensagem);
        listaAgendamentos.append(linha);
        atualizarContagem();
        return;
    }

    for (const agendamento of ordenados) {
        const linha = document.createElement("tr");
        linha.classList.toggle("linha-pausada", agendamento.pausado);
        const data = proximaOcorrencia(agendamento);
        const proximaData = agendamento.pausado ? "Pausada" :
            data ? data.toLocaleDateString("pt-BR") : "--";

        linha.append(
            criarCelula(`${agendamento.quantidade} g`),
            criarCelula(proximaData),
            criarCelula(agendamento.horario)
        );

        const acoes = document.createElement("td");
        acoes.className = "table-actions";
        acoes.append(criarBotaoIcone("editar", `Editar liberação das ${agendamento.horario}`, () => abrirModal(agendamento)));
        acoes.append(criarBotaoIcone(
            agendamento.pausado ? "retomar" : "pausar",
            agendamento.pausado ? `Retomar liberação das ${agendamento.horario}` : `Pausar liberação das ${agendamento.horario}`,
            () => alternarPausa(agendamento)
        ));
        acoes.append(criarBotaoIcone("remover", `Remover liberação das ${agendamento.horario}`, () => removerAgendamento(agendamento)));
        linha.append(acoes);

        if (!agendamento.pausado && data && applicationContext.bowlGrams !== null &&
            applicationContext.bowlGrams >= Number(agendamento.quantidade)) {
            const proximaDataCell = linha.cells[1];
            const aviso = document.createElement("small");
            aviso.className = "bowl-ready";
            aviso.textContent = `Já há ${applicationContext.bowlGrams} g na vasilha.`;
            const adiar = document.createElement("button");
            adiar.type = "button";
            adiar.className = "button-defer";
            adiar.textContent = "Adiar";
            adiar.addEventListener("click", () => abrirModalAdiar(agendamento, data));
            proximaDataCell.append(document.createElement("br"), aviso, document.createElement("br"), adiar);
        }
        listaAgendamentos.append(linha);
    }
    atualizarContagem();
}

function atualizarIlustracaoReservatorio(percentual) {
    const valido = percentual !== null;
    const proporcao = valido ? Math.min(1, Math.max(0, percentual / 100)) : 0;
    const texto = valido ? `Reservatório: ${Math.round(percentual)}%` : "Reservatório: --%";
    nivelIlustracao.style.transform = `scaleY(${proporcao})`;
    nivelIlustracao.classList.toggle("is-low", valido && percentual < 15);
    dicaReservatorio.textContent = texto;
    reservatorioIlustracao.setAttribute("aria-label", texto);
}

function atualizarStatusCapacidade(percentual) {
    const alerta = document.querySelector("#alerta-racao");
    if (percentual !== null && percentual < 15) {
        alerta.hidden = false;
        alerta.textContent = "Alerta: Capacidade do reservatório abaixo de 15%";
    } else {
        alerta.hidden = true;
    }
}

function alternarPausa(agendamento) {
    if (agendamento.pausado) {
        const conflito = validarIntervalo(agendamento.horario, agendamento.id);
        if (conflito) {
            alert(`Não é possível retomar esta liberação. ${conflito}`);
            return;
        }
    }
    agendamento.pausado = !agendamento.pausado;
    salvarAgendamentos();
    renderizarAgendamentos();
    registrarAtividade(`Liberação das ${agendamento.horario} ${agendamento.pausado ? "pausada" : "retomada"}.`);
}

function removerAgendamento(agendamento) {
    agendamentos = agendamentos.filter((item) => item.id !== agendamento.id);
    salvarAgendamentos();
    renderizarAgendamentos();
    registrarAtividade(`Liberação diária das ${agendamento.horario} removida.`);
}

function abrirModal(agendamento = null) {
    form.reset();
    idEmEdicao = agendamento?.id ?? null;
    modalTitulo.textContent = agendamento ? "Editar liberação diária" : "Adicionar liberação";
    botaoSalvar.textContent = agendamento ? "Salvar alterações" : "Adicionar";
    if (agendamento) {
        document.querySelector("#horario-liberacao").value = agendamento.horario;
        quantidadeRacao.value = agendamento.quantidade;
    }
    modal.showModal();
}

function abrirModalAdiar(agendamento, ocorrencia) {
    adiamentoAtual = { id: agendamento.id, ocorrencia };
    document.querySelector("#detalhe-liberacao-adiar").textContent =
        `Liberação diária prevista para ${ocorrencia.toLocaleString("pt-BR")}.`;
    formAdiar.reset();
    atualizarAvisoAdiamento();
    modalAdiar.showModal();
}

function formatarIntervalo(milisegundos) {
    const totalSegundos = Math.max(0, Math.floor(milisegundos / 1000));
    const horas = Math.floor(totalSegundos / 3600);
    const minutos = Math.floor((totalSegundos % 3600) / 60);
    const segundos = totalSegundos % 60;
    if (horas > 0) return `${horas} h ${minutos} min`;
    if (minutos > 0) return `${minutos} min ${segundos} s`;
    return `${segundos} s`;
}

function conflitoAdiamento(dataAdiamento, agendamento, ocorrenciaOriginal) {
    const conflitos = [];
    for (const outro of agendamentos) {
        if (outro.pausado) continue;
        for (let deslocamento = -1; deslocamento <= 1; deslocamento += 1) {
            const outraData = dataLocalEm(outro.horario, new Date(
                dataAdiamento.getFullYear(), dataAdiamento.getMonth(), dataAdiamento.getDate() + deslocamento
            ));
            if (outro.id === agendamento.id && Math.abs(outraData - ocorrenciaOriginal) < 60000) continue;
            const intervalo = Math.abs(dataAdiamento.getTime() - outraData.getTime());
            if (intervalo < INTERVALO_MINIMO_MS) conflitos.push({ data: outraData, intervalo });
        }
    }
    return conflitos.sort((a, b) => a.intervalo - b.intervalo)[0] || null;
}

function propostaAdiamento() {
    const agendamento = agendamentos.find((item) => item.id === adiamentoAtual?.id);
    if (!agendamento) return { valido: false, mensagem: "Selecione uma liberação para adiar." };
    const modo = formAdiar.querySelector('input[name="modo-adiar"]:checked').value;
    if (modo === "proxima") {
        return { valido: true, mensagem: "A liberação atual será pulada; o próximo horário diário permanecerá programado." };
    }
    const quantidade = Number(document.querySelector("#quantidade-tempo-adiar").value);
    const unidade = document.querySelector("#unidade-tempo-adiar").value;
    const fatores = { minutos: 60000, horas: 3600000, dias: 86400000 };
    if (!Number.isFinite(quantidade) || quantidade <= 0) {
        return { valido: false, mensagem: "Informe um tempo de adiamento válido." };
    }
    const data = new Date(adiamentoAtual.ocorrencia.getTime() + quantidade * fatores[unidade]);
    const conflito = conflitoAdiamento(data, agendamento, adiamentoAtual.ocorrencia);
    if (conflito) {
        return {
            valido: false,
            mensagem: `Tempo inválido: o intervalo até a próxima liberação (${conflito.data.toLocaleString("pt-BR")}) seria de ${formatarIntervalo(conflito.intervalo)}. O mínimo é 30 minutos.`
        };
    }
    return { valido: true, data, mensagem: `Adiamento válido para ${data.toLocaleString("pt-BR")}.` };
}

function atualizarAvisoAdiamento() {
    if (!adiamentoAtual) return;
    const proposta = propostaAdiamento();
    avisoConflitoAdiar.textContent = proposta.mensagem;
    avisoConflitoAdiar.className = `stock-alert ${proposta.valido ? "stock-sufficient" : "stock-insufficient"}`;
    camposTempoAdiar.hidden = formAdiar.querySelector('input[name="modo-adiar"]:checked').value !== "tempo";
    document.querySelector("#quantidade-tempo-adiar").required = !camposTempoAdiar.hidden;
}

function confirmarAdiamento(evento) {
    evento.preventDefault();
    const agendamento = agendamentos.find((item) => item.id === adiamentoAtual?.id);
    const proposta = propostaAdiamento();
    if (!proposta.valido) {
        alert(proposta.mensagem);
        return;
    }
    if (formAdiar.querySelector('input[name="modo-adiar"]:checked').value === "proxima") {
        agendamento.pularOcorrenciaEm = adiamentoAtual.ocorrencia.toISOString();
        agendamento.adiadaAte = null;
    } else {
        agendamento.adiadaAte = proposta.data.toISOString();
        agendamento.pularOcorrenciaEm = null;
    }
    salvarAgendamentos();
    renderizarAgendamentos();
    registrarAtividade(`Liberação das ${agendamento.horario} adiada.`);
    adiamentoAtual = null;
    modalAdiar.close();
}

function lerHistorico() {
    try {
        const lista = JSON.parse(localStorage.getItem(CHAVE_HISTORICO) || "[]");
        if (!Array.isArray(lista)) return [];
        return lista.filter((entrada) => entrada && Number.isFinite(entrada.timestamp) && typeof entrada.mensagem === "string");
    } catch (erro) {
        return historicoEmMemoria;
    }
}

function salvarHistorico(lista) {
    historicoEmMemoria = lista.slice(-LIMITE_HISTORICO);
    try {
        localStorage.setItem(CHAVE_HISTORICO, JSON.stringify(historicoEmMemoria));
    } catch (erro) {}
}

function renderizarHistorico() {
    const lista = lerHistorico();
    registroAtividade.replaceChildren();
    for (const entrada of [...lista].reverse()) {
        const item = document.createElement("li");
        item.textContent = `${new Date(entrada.timestamp).toLocaleString("pt-BR")} - ${entrada.mensagem}`;
        registroAtividade.append(item);
    }
    historicoVazio.hidden = lista.length > 0;
    botaoLimparHistorico.disabled = lista.length === 0;
}

function registrarAtividade(mensagem, ocorrencia = null) {
    const timestamp = ocorrencia ? ocorrencia.getTime() : Date.now();
    const id = ocorrencia ? `${timestamp}_auto` : null;
    const lista = lerHistorico();
    if (id && lista.some((entrada) => entrada.id === id)) return;
    lista.push(id ? { id, timestamp, mensagem } : { timestamp, mensagem });
    lista.sort((a, b) => a.timestamp - b.timestamp);
    salvarHistorico(lista);
    renderizarHistorico();
}

function formatarContagem(milisegundos) {
    const segundosTotais = Math.max(0, Math.floor(milisegundos / 1000));
    const dias = Math.floor(segundosTotais / 86400);
    const horas = Math.floor((segundosTotais % 86400) / 3600);
    const minutos = Math.floor((segundosTotais % 3600) / 60);
    const segundos = segundosTotais % 60;
    if (dias > 0) return `em ${dias} ${dias === 1 ? "dia" : "dias"}, ${horas} h ${minutos} min`;
    if (horas > 0) return `em ${horas} h ${minutos} min ${segundos} s`;
    if (minutos > 0) return `em ${minutos} min ${segundos} s`;
    return `em ${segundos} s`;
}

function iniciarFeedbackLiberacao() {
    if (Date.now() < liberacaoEmAndamentoAte) return;
    liberacaoEmAndamentoAte = Date.now() + TEMPO_ABERTURA_MS;
    bloquearComporta();
    atualizarContagem();
    clearTimeout(temporizadorLiberacao);
    temporizadorLiberacao = setTimeout(() => {
        liberacaoEmAndamentoAte = 0;
        temporizadorLiberacao = null;
        atualizarContagem();
    }, TEMPO_ABERTURA_MS);
}

function obterProximaLiberacao(agora = new Date()) {
    const candidatas = agendamentos.flatMap((item) => {
        if (item.pausado) return [];
        const proximas = gerarOcorrencias(item, agora, 2);
        return proximas.length ? [{ item, data: proximas[0] }] : [];
    });
    candidatas.sort((a, b) => a.data - b.data);
    return candidatas[0] || null;
}

function atualizarContagem() {
    if (horariosRecebidos && calcularAssinaturaTabela() !== assinaturaTabela) {
        renderizarAgendamentos();
        return;
    }
    const agora = new Date();
    if (Date.now() < liberacaoEmAndamentoAte) {
        const segundos = Math.max(0, Math.ceil((liberacaoEmAndamentoAte - Date.now()) / 1000));
        proximaLiberacao.textContent = `Efetuando liberação, aguardando ${segundos} segundos…`;
        return;
    }

    if (!horariosRecebidos) {
        proximaLiberacao.textContent = "Aguardando horários programados…";
        return;
    }

    const proxima = obterProximaLiberacao(agora);
    if (!proxima) {
        proximaLiberacao.textContent = "Não há liberações programadas";
        return;
    }
    const restante = proxima.data.getTime() - agora.getTime();
    const chaveEvento = `${proxima.item.id}-${proxima.data.toISOString()}`;
    if (restante <= 1000 && chaveEvento !== ultimaChaveProcessada) {
        ultimaChaveProcessada = chaveEvento;
        registrarAtividade(`Efetuando liberação das ${proxima.item.horario}; aguardando 5 segundos.`, proxima.data);
        iniciarFeedbackLiberacao();
        return;
    }
    proximaLiberacao.textContent = formatarContagem(restante);
}

function renderizarContexto(contexto) {
    const estado = document.querySelector("#estado-conexao");
    const indicador = document.querySelector("#status-indicador");
    if (contexto.connected) {
        estado.textContent = "Conectado";
        indicador.className = "status-dot status-connected";
    } else if (contexto.configured && !contexto.error) {
        estado.textContent = "Conectando";
        indicador.className = "status-dot status-waiting";
    } else {
        estado.textContent = contexto.error ? "Desconectado" : "Sem conexão";
        indicador.className = "status-dot status-disconnected";
    }

    const atualizado = document.querySelector("#ultima-atualizacao");
    if (contexto.updatedAt) {
        atualizado.dateTime = contexto.updatedAt.toISOString();
        atualizado.textContent = contexto.updatedAt.toLocaleString("pt-BR");
    } else {
        atualizado.textContent = "--";
    }

    const percentual = contexto.reservoirPercent;
    const nivel = document.querySelector("#nivel-reservatorio");
    nivel.textContent = percentual === null ? "--%" : `${Math.round(percentual)}%`;
    nivel.value = percentual ?? "";
    const vasilha = contexto.bowlGrams;
    document.querySelector("#peso-vasilha").textContent = vasilha === null ? "-- g" : `${vasilha} g`;
    document.querySelector("#peso-vasilha").value = vasilha ?? "";
    referenciaVasilha.textContent = vasilha === null ? "-- g" : `${vasilha} g`;
    referenciaCapacidade.textContent = percentual === null ? "--%" : `${Math.round(percentual)}%`;
    atualizarStatusCapacidade(percentual);
    atualizarIlustracaoReservatorio(percentual);

    if (contexto.dailyPortions !== null || contexto.pausedPortions !== null) {
        horariosRecebidos = true;
        agendamentos = montarAgendamentos(contexto);
    }
    if (contexto.dispensing && !estadoLiberacaoRemotaAnterior) iniciarFeedbackLiberacao();
    estadoLiberacaoRemotaAnterior = contexto.dispensing;
    renderizarAgendamentos();
}

document.querySelector("#abrir-modal-agendamento").addEventListener("click", () => abrirModal());
document.querySelector("#cancelar-agendamento").addEventListener("click", () => modal.close());
modal.addEventListener("click", (evento) => {
    if (evento.target === modal) modal.close();
});
modal.addEventListener("close", () => {
    form.reset();
    idEmEdicao = null;
    modalTitulo.textContent = "Adicionar liberação";
    botaoSalvar.textContent = "Adicionar";
});
form.addEventListener("submit", (evento) => {
    evento.preventDefault();
    const horario = document.querySelector("#horario-liberacao").value;
    const quantidade = Number(quantidadeRacao.value);
    const conflito = validarIntervalo(horario, idEmEdicao);
    if (conflito) {
        alert(conflito);
        return;
    }
    const anterior = agendamentos.find((item) => item.id === idEmEdicao);
    const novo = {
        id: horario,
        horario,
        quantidade,
        dias: TODOS_OS_DIAS,
        pausado: anterior?.pausado ?? false,
        adiadaAte: null,
        pularOcorrenciaEm: null
    };
    agendamentos = agendamentos.filter((item) => item.id !== idEmEdicao && item.id !== horario);
    agendamentos.push(novo);
    salvarAgendamentos();
    renderizarAgendamentos();
    registrarAtividade(`Liberação diária das ${horario} ${anterior ? "atualizada" : "adicionada"} (${quantidade} g).`);
    modal.close();
});

document.querySelector("#cancelar-adiar").addEventListener("click", () => modalAdiar.close());
modalAdiar.addEventListener("click", (evento) => {
    if (evento.target === modalAdiar) modalAdiar.close();
});
formAdiar.addEventListener("change", atualizarAvisoAdiamento);
formAdiar.addEventListener("input", atualizarAvisoAdiamento);
formAdiar.addEventListener("submit", confirmarAdiamento);

function atualizarAvisoCooldown() {
    const restante = Math.ceil((bloqueioAte - Date.now()) / 1000);
    if (restante <= 0) {
        avisoCooldown.hidden = true;
        return;
    }
    avisoCooldown.textContent = `Comporta em cooldown: aguarde ${restante} s para acionar novamente.`;
    avisoCooldown.hidden = false;
}

function bloquearComporta() {
    bloqueioAte = Math.max(bloqueioAte, Date.now() + BLOQUEIO_COMPORTA_MS);
    botaoAbrirComporta.disabled = true;
    botaoFecharComporta.disabled = true;
    clearTimeout(temporizadorBloqueioComporta);
    temporizadorBloqueioComporta = setTimeout(liberarComporta, bloqueioAte - Date.now());
    clearInterval(intervaloAvisoCooldown);
    intervaloAvisoCooldown = setInterval(atualizarAvisoCooldown, 250);
    atualizarAvisoCooldown();
}

function liberarComporta() {
    clearTimeout(temporizadorBloqueioComporta);
    clearInterval(intervaloAvisoCooldown);
    temporizadorBloqueioComporta = null;
    intervaloAvisoCooldown = null;
    bloqueioAte = 0;
    botaoAbrirComporta.disabled = false;
    botaoFecharComporta.disabled = false;
    atualizarAvisoCooldown();
}

botaoAbrirComporta.addEventListener("click", async () => {
    if (botaoAbrirComporta.disabled) return;
    bloquearComporta();
    try {
        await writeToDatabase("liberar_racao", true);
        registrarAtividade("Comando para abrir a comporta enviado.");
        iniciarFeedbackLiberacao();
        clearTimeout(temporizadorComporta);
        temporizadorComporta = setTimeout(async () => {
            temporizadorComporta = null;
            try {
                await writeToDatabase("liberar_racao", false);
                registrarAtividade("Liberação concluída; contador retomado.");
            } catch (erro) {
                registrarAtividade(`Não foi possível encerrar o comando: ${erro.message}`);
            }
        }, TEMPO_ABERTURA_MS);
    } catch (erro) {
        liberarComporta();
        registrarAtividade(`Não foi possível enviar o comando de abertura: ${erro.message}`);
    }
});

botaoFecharComporta.addEventListener("click", async () => {
    if (botaoFecharComporta.disabled) return;
    bloquearComporta();
    clearTimeout(temporizadorComporta);
    clearTimeout(temporizadorLiberacao);
    temporizadorComporta = null;
    temporizadorLiberacao = null;
    liberacaoEmAndamentoAte = 0;
    try {
        await writeToDatabase("liberar_racao", false);
        registrarAtividade("Comando para fechar a comporta enviado.");
        atualizarContagem();
    } catch (erro) {
        liberarComporta();
        registrarAtividade(`Não foi possível enviar o comando de fechamento: ${erro.message}`);
    }
});

atualizarStatusCapacidade(applicationContext.reservoirPercent);
renderizarAgendamentos();
botaoLimparHistorico.addEventListener("click", () => {
    if (!confirm("Limpar todo o histórico de atividades?")) return;
    salvarHistorico([]);
    renderizarHistorico();
});

window.addEventListener("storage", (evento) => {
    if (evento.key === CHAVE_HISTORICO || evento.key === null) renderizarHistorico();
});

renderizarHistorico();
subscribeToContext(renderizarContexto);
connectRealtimeDatabase();
setInterval(atualizarContagem, 1000);
