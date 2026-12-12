(function () {
    const KEY = "comedouro-tema";
    const root = document.documentElement;

    function lerTemaSalvo() {
        try {
            return localStorage.getItem(KEY);
        } catch (e) {
            return null;
        }
    }

    function salvarTema(tema) {
        try {
            localStorage.setItem(KEY, tema);
        } catch (e) {}
    }

    function aplicarTema(tema) {
        root.setAttribute("data-theme", tema);
    }

    const salvo = lerTemaSalvo();
    const inicial = salvo === "dark" || salvo === "light"
        ? salvo
        : (window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");

    aplicarTema(inicial);

    document.addEventListener("DOMContentLoaded", function () {
        const toggle = document.getElementById("alternar-tema");
        if (!toggle) return;
        toggle.checked = root.getAttribute("data-theme") === "dark";
        toggle.addEventListener("change", function () {
            const tema = toggle.checked ? "dark" : "light";
            aplicarTema(tema);
            salvarTema(tema);
        });
    });
})();
