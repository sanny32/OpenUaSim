(function () {
  "use strict";

  var STORAGE_LANG_KEY = "openuasim-lang";

  var TRANSLATIONS = {
    en: {
      "meta.title": "OpenUaSim — Open source OPC UA simulation server",
      "meta.description": "OpenUaSim is an open source OPC UA simulation server with a desktop UI for building address spaces, simulating signals, methods, alarms and history. Available for Windows, Linux and macOS.",
      "nav.features": "Features",
      "nav.download": "Download",
      "nav.docs": "Documentation",
      "docs.method-scenarios": "Method Scenarios",
      "docs.method-scenarios.desc": "Create a method that opens or closes a valve and returns its new state to the client.",
      "docs.signal-simulation": "Signal Simulation",
      "docs.signal-simulation.desc": "Set the range and timing of a simulated motor speed and try other waveforms.",
      "docs.getting-started": "Getting Started",
      "docs.getting-started.desc": "Start the sample server, connect an OPC UA client and watch the motor speed change.",
      "docs.scripts": "Use JavaScript to read and update OPC UA variables. Run a script by hand, on a timer, or when a value changes or a client calls a method.",
      "docs.guide": "Scripting with JavaScript",
      "docs.api": "JavaScript API Reference",
      "docs.api.desc": "Look up OpenUaSim functions, event parameters, method responses and execution limits.",
      "hero.title": "Open source OPC\u00A0UA <span class=\"grad\">simulation\u00A0server</span>",
      "hero.lead": "Build custom address spaces, simulate signals, automate tasks with JavaScript, and configure methods, alarms and history.",
      "hero.download": "Download",
      "hero.github": "GitHub Repository",
      "theme.dark": "Dark",
      "theme.light": "Light",
      "features.title": "Built for OPC\u00A0UA simulation",
      "features.subtitle": "Design realistic industrial address spaces and test client behavior without physical PLC hardware.",
      "f1.title": "Address Space & NodeSet2",
      "f1.desc": "Create folders, objects and scalar or array variables with configurable quality, or import NodeSet2 companion models.",
      "f2.title": "Signal Simulation",
      "f2.desc": "Simulate sine, square, triangle, ramp, random and step waveforms, Boolean toggles, counters and value lists.",
      "f3.title": "Method Scenarios",
      "f3.desc": "Define callable OPC\u00A0UA methods with typed arguments, output sources and ordered variable assignments.",
      "f4.title": "Alarms & History",
      "f4.desc": "Trigger numeric limit and Boolean off-normal alarms with acknowledgement, plus in-memory HistoryRead support.",
      "f5.title": "Secure Endpoints & LDS",
      "f5.desc": "Configure security policies, encryption, user credentials, X.509 certificates and Local Discovery Server registration.",
      "f6.title": "Cross-Platform",
      "f6.desc": "Native desktop experience with light and dark themes, packaged for Windows, Linux and macOS.",
      "download.title": "Get OpenUaSim",
      "download.subtitle": "Choose your platform and start simulating OPC\u00A0UA servers today.",
      "download.latest": "Latest release:",
      "download.prerelease": " (pre-release)",
      "download.winNote": "For Windows 10 and 11 (64-bit)",
      "download.winBtn": "Download for Windows",
      "download.winPkg": "x64 installer",
      "download.linuxNote": "For modern Linux distributions (64-bit)",
      "download.linuxBtn": "Download for Linux",
      "download.macNote": "For macOS 15+ (Apple silicon)",
      "download.macBtn": "Download for macOS",
      "download.macPkg": "Disk image (.dmg)",
      "footer.desc1": "Open source OPC UA simulation server.",
      "footer.desc2": "Build, simulate and test OPC UA address spaces.",
      "footer.copyright": "© 2026 Alexandr Ananev. All rights reserved.",
      "footer.links": "Links",
      "footer.github": "GitHub Repository",
      "footer.releases": "Releases",
      "footer.docs": "Documentation",
      "footer.license": "License",
      "footer.licenseText": "Licensed under the <a href=\"https://github.com/sanny32/OpenUaSim/blob/main/LICENSE\">MIT License</a>.",
      "footer.licenseFree": "Free to use, modify and distribute.",
      "footer.community": "Community",
      "footer.discussions": "Discussions",
      "footer.building": "Building from source",
      "footer.issues": "Report an Issue"
    },
    ru: {
      "meta.title": "OpenUaSim — Симулятор OPC UA сервера с открытым исходным кодом",
      "meta.description": "OpenUaSim — симулятор OPC UA сервера с открытым исходным кодом и графическим интерфейсом для создания адресных пространств, имитации сигналов, методов, тревог и истории. Доступен для Windows, Linux и macOS.",
      "nav.features": "Возможности",
      "nav.download": "Скачать",
      "nav.docs": "Документация",
      "docs.method-scenarios": "Сценарии методов",
      "docs.method-scenarios.desc": "Создайте метод, который открывает или закрывает клапан и возвращает клиенту его новое состояние.",
      "docs.signal-simulation": "Симуляция сигналов",
      "docs.signal-simulation.desc": "Настройте диапазон и период изменения скорости двигателя, попробуйте другие формы сигнала.",
      "docs.getting-started": "Начало работы",
      "docs.getting-started.desc": "Запустите сервер с примером проекта, подключите клиент OPC UA и проследите за изменением скорости двигателя.",
      "docs.scripts": "Скрипты на JavaScript могут читать и менять значения переменных OPC UA. Запускайте их вручную, по таймеру, при изменении значения или вызове метода.",
      "docs.guide": "Как писать скрипты на JavaScript",
      "docs.api": "Справочник по JavaScript API",
      "docs.api.desc": "Функции и объекты OpenUaSim, параметры событий, ответы методов и ограничения выполнения скриптов.",
      "hero.title": "Открытый симулятор <span class=\"grad\">OPC\u00A0UA сервера</span>",
      "hero.lead": "Создавайте адресные пространства, имитируйте сигналы, пишите скрипты на JavaScript, настраивайте методы, тревоги и историю.",
      "hero.download": "Скачать",
      "hero.github": "Репозиторий GitHub",
      "theme.dark": "Тёмная",
      "theme.light": "Светлая",
      "features.title": "Создан для симуляции OPC\u00A0UA",
      "features.subtitle": "Проектируйте промышленные адресные пространства и тестируйте OPC\u00A0UA клиенты без реального ПЛК.",
      "f1.title": "Адресное пространство и NodeSet2",
      "f1.desc": "Создавайте папки, объекты, скалярные и массивные переменные с настраиваемым качеством или импортируйте модели NodeSet2.",
      "f2.title": "Симуляция сигналов",
      "f2.desc": "Генерируйте синус, меандр, треугольник, пилу, случайные и ступенчатые сигналы, булевы переключатели, счётчики и списки значений.",
      "f3.title": "Сценарии методов",
      "f3.desc": "Настраивайте вызываемые OPC\u00A0UA методы с типизированными аргументами, источниками выходов и последовательным изменением переменных.",
      "f4.title": "Тревоги и история",
      "f4.desc": "Имитируйте аналоговые и дискретные тревоги с квитированием, а также хранение истории значений в памяти для HistoryRead.",
      "f5.title": "Безопасность и LDS",
      "f5.desc": "Настраивайте политики безопасности, шифрование, учётные данные, сертификаты X.509 и регистрацию на Local Discovery Server.",
      "f6.title": "Кроссплатформенность",
      "f6.desc": "Нативное приложение со светлой и тёмной темой, собранное для Windows, Linux и macOS.",
      "download.title": "Скачать OpenUaSim",
      "download.subtitle": "Выберите платформу и начните работу с симулятором OPC\u00A0UA уже сегодня.",
      "download.latest": "Последний релиз:",
      "download.prerelease": " (пререлиз)",
      "download.winNote": "Для Windows 10 и 11 (64-бит)",
      "download.winBtn": "Скачать для Windows",
      "download.winPkg": "Установщик x64",
      "download.linuxNote": "Для современных дистрибутивов Linux (64-бит)",
      "download.linuxBtn": "Скачать для Linux",
      "download.macNote": "Для macOS 15+ (Apple silicon)",
      "download.macBtn": "Скачать для macOS",
      "download.macPkg": "Образ диска (.dmg)",
      "footer.desc1": "Симулятор OPC UA сервера с открытым исходным кодом.",
      "footer.desc2": "Создавайте, симулируйте и тестируйте адресные пространства OPC UA.",
      "footer.copyright": "© 2026 Александр Ананьев. Все права защищены.",
      "footer.links": "Ссылки",
      "footer.github": "Репозиторий GitHub",
      "footer.releases": "Релизы",
      "footer.docs": "Документация",
      "footer.license": "Лицензия",
      "footer.licenseText": "Распространяется под <a href=\"https://github.com/sanny32/OpenUaSim/blob/main/LICENSE\">лицензией MIT</a>.",
      "footer.licenseFree": "Свободно для использования, изменения и распространения.",
      "footer.community": "Сообщество",
      "footer.discussions": "Обсуждения",
      "footer.building": "Сборка из исходников",
      "footer.issues": "Сообщить об ошибке"
    }
  };

  function detectLanguage() {
    var params = new URLSearchParams(window.location.search);
    var fromQuery = params.get("lang");
    if (fromQuery && TRANSLATIONS[fromQuery]) {
      return fromQuery;
    }

    try {
      var saved = window.localStorage.getItem(STORAGE_LANG_KEY);
      if (saved && TRANSLATIONS[saved]) {
        return saved;
      }
    } catch (e) {}

    var langs = navigator.languages || [navigator.language || "en"];
    for (var i = 0; i < langs.length; i++) {
      var code = String(langs[i]).toLowerCase().slice(0, 2);
      if (TRANSLATIONS[code]) {
        return code;
      }
    }
    return "en";
  }

  var LANGUAGES = {
    en: { name: "English", flag: "https://flagcdn.com/w20/us.png", alt: "EN" },
    ru: { name: "Русский", flag: "https://flagcdn.com/w20/ru.png", alt: "RU" }
  };

  function initLanguageToggle() {
    var dropdown = document.getElementById("langDropdown");
    var btn = document.getElementById("langDropdownBtn");
    var currentFlag = document.getElementById("langCurrentFlag");
    var currentName = document.getElementById("langCurrentName");
    var options = document.querySelectorAll(".lang-option[data-lang]");

    function setOpen(open) {
      if (!dropdown || !btn) {
        return;
      }
      dropdown.classList.toggle("open", open);
      btn.setAttribute("aria-expanded", String(open));
    }

    function applyLanguage(lang, persist) {
      var dict = TRANSLATIONS[lang] || TRANSLATIONS.en;
      var meta = LANGUAGES[lang] || LANGUAGES.en;
      document.documentElement.lang = lang;
      document.title = dict["meta.title"];

      var metaDesc = document.querySelector("meta[name='description']");
      if (metaDesc && dict["meta.description"]) {
        metaDesc.setAttribute("content", dict["meta.description"]);
      }

      document.querySelectorAll("[data-i18n]").forEach(function (el) {
        var key = el.getAttribute("data-i18n");
        if (dict[key] !== undefined) {
          el.textContent = dict[key];
        }
      });

      document.querySelectorAll("[data-i18n-html]").forEach(function (el) {
        var key = el.getAttribute("data-i18n-html");
        if (dict[key] !== undefined) {
          el.innerHTML = dict[key];
        }
      });

      if (currentFlag) {
        currentFlag.src = meta.flag;
        currentFlag.alt = meta.alt;
      }
      if (currentName) {
        currentName.textContent = meta.name;
      }

      options.forEach(function (opt) {
        var active = opt.getAttribute("data-lang") === lang;
        opt.classList.toggle("active", active);
        opt.setAttribute("aria-selected", String(active));
      });

      if (persist) {
        try {
          window.localStorage.setItem(STORAGE_LANG_KEY, lang);
        } catch (e) {}
      }
    }

    if (btn) {
      btn.addEventListener("click", function (event) {
        event.stopPropagation();
        setOpen(!dropdown.classList.contains("open"));
      });
    }

    options.forEach(function (opt) {
      opt.addEventListener("click", function () {
        applyLanguage(opt.getAttribute("data-lang"), true);
        setOpen(false);
      });
    });

    document.addEventListener("click", function (event) {
      if (dropdown && !dropdown.contains(event.target)) {
        setOpen(false);
      }
    });

    document.addEventListener("keydown", function (event) {
      if (event.key === "Escape") {
        setOpen(false);
      }
    });

    applyLanguage(detectLanguage(), false);
  }

  function initThemeToggle() {
    var shot = document.getElementById("app-screenshot");
    var darkButtons = document.querySelectorAll(".btn-theme-dark");
    var lightButtons = document.querySelectorAll(".btn-theme-light");
    var manualSelection = false;

    function setButtonsState(buttons, active) {
      buttons.forEach(function (button) {
        button.classList.toggle("active", active);
        button.setAttribute("aria-pressed", String(active));
      });
    }

    function setTheme(theme) {
      var dark = theme === "dark";
      shot.src = dark ? "assets/app-dark.png" : "assets/app-light.png";
      shot.alt = dark
        ? "OpenUaSim Objects tab with motor speed, simulation properties and event log"
        : "OpenUaSim Overview tab with server status, script activity and event log";
      setButtonsState(darkButtons, dark);
      setButtonsState(lightButtons, !dark);
    }

    darkButtons.forEach(function (button) {
      button.addEventListener("click", function () {
        manualSelection = true;
        setTheme("dark");
      });
    });
    lightButtons.forEach(function (button) {
      button.addEventListener("click", function () {
        manualSelection = true;
        setTheme("light");
      });
    });

    var mediaQuery = window.matchMedia && window.matchMedia("(prefers-color-scheme: light)");
    if (mediaQuery) {
      setTheme(mediaQuery.matches ? "light" : "dark");
      if (mediaQuery.addEventListener) {
        mediaQuery.addEventListener("change", function (event) {
          if (!manualSelection) {
            setTheme(event.matches ? "light" : "dark");
          }
        });
      }
    }

    new Image().src = "assets/app-light.png";
    new Image().src = "assets/app-dark.png";
  }

  function initDownloadLinks() {
    var repo = "sanny32/OpenUaSim";

    function assetUrl(assets, pattern) {
      for (var i = 0; i < assets.length; i++) {
        if (pattern.test(assets[i].name)) {
          return assets[i].browser_download_url;
        }
      }
      return null;
    }

    function setLink(id, url) {
      if (url) {
        document.getElementById(id).href = url;
      }
    }

    fetch("https://api.github.com/repos/" + repo + "/releases?per_page=10")
      .then(function (response) {
        if (!response.ok) {
          throw new Error("HTTP " + response.status);
        }
        return response.json();
      })
      .then(function (releases) {
        var release = null;
        for (var i = 0; i < releases.length; i++) {
          if (!releases[i].draft) {
            release = releases[i];
            break;
          }
        }
        if (!release) {
          return;
        }

        var assets = release.assets || [];
        var appImage = assetUrl(assets, /\.AppImage$/i);
        setLink("dl-windows", assetUrl(assets, /win64.*\.exe$/i) || assetUrl(assets, /\.exe$/i));
        setLink("dl-linux", appImage);
        setLink("dl-appimage", appImage);
        setLink("dl-deb", assetUrl(assets, /\.deb$/i));
        setLink("dl-rpm", assetUrl(assets, /\.rpm$/i));
        setLink("dl-macos", assetUrl(assets, /\.dmg$/i));

        document.getElementById("release-version").textContent = release.tag_name;
        document.getElementById("release-link").href = release.html_url;
        document.getElementById("release-prerelease").hidden = !release.prerelease;
        document.getElementById("release-info").hidden = false;
      })
      .catch(function () {});
  }

  initLanguageToggle();
  initThemeToggle();
  initDownloadLinks();
})();
