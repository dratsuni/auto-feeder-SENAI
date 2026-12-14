#pragma once

#define BOTAO_TIGELA "<form action='/tigela'><button>Configurar tigela</button></form><br>"
#define BOTAO_SAIR "<form method='post' action='/sair'><button>Sair</button></form><br>"

static const char modelo_fuso[] = R"HTML(
<label for="fuso">Fuso horário do comedouro</label>
<select name="fuso" id="fuso" required>
    <option value="">Selecione o fuso</option>
    <option value="2"%s>Fernando de Noronha (UTC-2)</option>
    <option value="3"%s>Brasília / Bahia (UTC-3)</option>
    <option value="4"%s>Manaus / Cuiabá (UTC-4)</option>
    <option value="5"%s>Acre / Eirunepé (UTC-5)</option>
</select>
)HTML";

static const char script_comum[] = R"HTML(
<script>
document.addEventListener('DOMContentLoaded', function () {
    const botao = document.querySelector('form[action="/wifi"] button');
    if (botao) botao.textContent = 'Configurar Wi-Fi';
    const lista = document.getElementById('fuso');
    if (!lista || lista.value) return;

    const fusos = {
        Noronha: 2, Araguaina: 3, Bahia: 3, Belem: 3, Fortaleza: 3,
        Maceio: 3, Recife: 3, Santarem: 3, Sao_Paulo: 3, Boa_Vista: 4,
        Campo_Grande: 4, Cuiaba: 4, Manaus: 4, Porto_Velho: 4,
        Eirunepe: 5, Rio_Branco: 5
    };
    const zona = window.Intl && Intl.DateTimeFormat().resolvedOptions().timeZone;
    if (zona && zona.startsWith('America/')) {
        const fuso = fusos[zona.slice(8)];
        if (fuso) lista.value = fuso;
    }
});
</script>
)HTML";

static const char script_wifi[] = R"HTML(
<script>
function tamanhoBytes(texto){
    return new Blob([texto]).size;
}

async function enviarWifi(botao, aviso, dados){
    botao.disabled = true;
    aviso.textContent = 'Conectando ao Wi-Fi...';
    const controle = new AbortController();
    const limite = setTimeout(() => controle.abort(), 25000);
    const opcoes = {signal: controle.signal, cache: 'no-store'};
    try {
        const envio = await fetch(botao.form.action, {...opcoes, method: 'POST', body: dados});
        const tentativa = envio.headers.get('X-Tentativa');
        if (!envio.ok || !tentativa) throw new Error();
        const resposta = await fetch('/resultado-wifi', opcoes);
        if (!resposta.ok || resposta.headers.get('X-Tentativa') !== tentativa) throw new Error();
        const resultado = await resposta.text();
        if (resultado === 'conectado') {
            aviso.textContent = 'Wi-Fi conectado!';
            return;
        }
        if (resultado !== 'falha') throw new Error();
        aviso.textContent = 'Não foi possível conectar. Verifique a rede e a senha.';
    } catch {
        aviso.textContent = 'Confira a conexão no visor do comedouro. Se ainda estiver em configuração, reconecte-se à rede Comedouro e tente novamente.';
    } finally {
        clearTimeout(limite);
    }
    botao.textContent = 'Tentar novamente';
    botao.disabled = false;
}

document.addEventListener('DOMContentLoaded', function () {
    const rede = document.getElementById('s');
    const senha = document.getElementById('p');
    if (!rede || !senha) return;

    document.querySelector('label[for=s]').textContent = 'Rede Wi-Fi';
    document.querySelector('label[for=p]').textContent = 'Senha';
    document.querySelector('label[for=showpass]').textContent = 'Mostrar senha';
    const etapa = new URLSearchParams(location.search).get('etapa') === '2';
    if (etapa) {
        document.querySelector('.wrap').insertAdjacentHTML(
            'afterbegin',
            '<p style="font:1.1em sans-serif">Etapa 2 de 2</p>' +
            '<h2>Configurar Wi-Fi</h2>'
        );
        const atualizar = document.querySelector('form[action^="/wifi?refresh"]');
        if (atualizar) atualizar.action = '/wifi?etapa=2&refresh=1';
    }
    const form = rede.form;
    const conectar = form.querySelector('button');
    const salva = etapa ? '' : rede.placeholder;
    conectar.textContent = etapa ? 'Conectar e concluir' : 'Conectar';
    const aviso = document.createElement('p');
    aviso.setAttribute('role', 'status');
    conectar.before(aviso);
    rede.required = !salva;

    const redes = Array.from(document.querySelectorAll('a[data-ssid]'));

    function atualizarSenha(item){
        if (!item){
            item = redes.find(a => a.dataset.ssid === rede.value);
            senha.disabled = !!item && !item.nextElementSibling.classList.contains('l');
        }
        senha.required = !senha.disabled && (!!item || !rede.value);
        if (senha.disabled) senha.value = '';
    }

    for (const item of redes){
        item.addEventListener('click', () => atualizarSenha(item));
    }
    rede.oninput = () => atualizarSenha();
    atualizarSenha();

    form.addEventListener('submit', function (evento) {
        evento.preventDefault();
        if (conectar.disabled) return;
        const nome = rede.value || salva;
        const tamanho = tamanhoBytes(senha.value);
        if (!nome.trim() || tamanhoBytes(nome) > 32) {
            aviso.textContent = 'Confira o nome da rede. Se possível, selecione uma rede da lista.';
            return;
        }
        if (tamanho && tamanho < 8) {
            aviso.textContent = 'A senha é muito curta.';
            return;
        }
        if (tamanho >= 64 && !/^[a-f0-9]{64}$/i.test(senha.value)) {
            aviso.textContent = 'Confira o tamanho da senha.';
            return;
        }
        const dados = new URLSearchParams(new FormData(form));
        dados.set('s', nome);
        enviarWifi(conectar, aviso, dados);
    });
});
</script>
)HTML";

static const char inicio_tigela[] = R"HTML(<!doctype html><html lang="pt-BR"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Configurar tigela</title>
<style>body{font:1.1em sans-serif;max-width:23em;margin:2em auto;padding:0 1em}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:.6em;margin:.5em 0}
button{background:#1fa3ec;color:white;border:0;border-radius:.3em}</style>
)HTML";

static const char campo_capacidade[] = R"HTML(<h2>Configurar tigela</h2>
<form method="post" action="/tigela">
<label>Capacidade de ração (g)
<input name="gramas" type="number" inputmode="numeric" required min="1" max=")HTML";

static const char etapa_tigela[] = "<p>Etapa 1 de 2</p>";
static const char aviso_rede_salva[] = "<p>Usaremos a rede Wi-Fi salva.</p>";
static const char instrucoes_tigela[] = "<p>Coloque a tigela vazia na balança. Deixe-a parada até a confirmação.</p>";
static const char botao_salvar_tigela[] = "<button>Zerar balança e salvar</button></form><p><a href='/'>Voltar</a></p>";
static const char botao_continuar[] = "<button>Zerar e continuar</button></form>";
static const char inicio_resposta[] = "<meta name='viewport' content='width=device-width,initial-scale=1'><h2>";
static const char link_tigela[] = "</h2><a href='/tigela'>Configurar tigela</a>";
static const char link_menu[] = " · <a href='/'>Voltar ao menu</a>";
