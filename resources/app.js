(function () {
  "use strict";

  var engines = {
    ddg: "https://duckduckgo.com/?q=",
    google: "https://www.google.com/search?q=",
    bing: "https://www.bing.com/search?q=",
    yandex: "https://yandex.com/search/?text="
  };

  var engineNames = {
    ddg: "DuckDuckGo",
    google: "Google",
    bing: "Bing",
    yandex: "Yandex"
  };

  var engineSelect = document.getElementById("engine");
  var engineStatus = document.getElementById("engine-status");
  var queryInput = document.getElementById("query");
  var form = document.getElementById("search-form");

  function updateEngineStatus() {
    engineStatus.textContent = engineNames[engineSelect.value] || engineNames.ddg;
  }

  try {
    var saved = localStorage.getItem("shrike.searchEngine");
    if (saved && engines[saved]) engineSelect.value = saved;
  } catch (e) {}
  updateEngineStatus();

  engineSelect.addEventListener("change", function () {
    try { localStorage.setItem("shrike.searchEngine", engineSelect.value); } catch (e) {}
    updateEngineStatus();
  });

  form.addEventListener("submit", function (event) {
    event.preventDefault();
    var text = queryInput.value.trim();
    if (!text) return;
    var base = engines[engineSelect.value] || engines.ddg;
    if (/^https?:\/\//i.test(text)) {
      window.location.href = text;
      return;
    }
    if (/^[a-z0-9-]+(\.[a-z0-9-]+)+(\/\S*)?$/i.test(text) && text.indexOf(" ") === -1) {
      window.location.href = "https://" + text;
      return;
    }
    window.location.href = base + encodeURIComponent(text);
  });

  var blockedEl = document.getElementById("blocked");
  var rulesEl = document.getElementById("rules");
  var allowListEl = document.getElementById("allowlist");
  var allowCountEl = document.getElementById("allowlist-count");
  var allowInput = document.getElementById("allow-add");
  var allowBtn = document.getElementById("allow-add-btn");
  var allowError = document.getElementById("allow-error");

  function isTypingTarget(target) {
    if (!target) return false;
    var tag = target.tagName;
    return tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT" || target.isContentEditable;
  }

  document.addEventListener("keydown", function (event) {
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "k") {
      event.preventDefault();
      queryInput.focus();
      queryInput.select();
      return;
    }
    if (event.key === "/" && !event.ctrlKey && !event.metaKey && !event.altKey && !isTypingTarget(event.target)) {
      event.preventDefault();
      queryInput.focus();
      queryInput.select();
      return;
    }
    if (event.key === "Escape") {
      if (event.target === queryInput && queryInput.value) {
        event.preventDefault();
        queryInput.value = "";
      } else if (event.target === allowInput && allowInput.value) {
        event.preventDefault();
        allowInput.value = "";
        allowError.textContent = "";
      }
    }
  });

  function renderState(rebuildList) {
    if (!window.shrike) {
      allowListEl.innerHTML = '<li class="empty">Native settings bridge is not available.</li>';
      allowCountEl.textContent = "0";
      return;
    }
    var state = { blocked: 0, rules: 0, allowlist: [] };
    try {
      state = JSON.parse(window.shrike.getState());
    } catch (e) {}
    blockedEl.textContent = String(state.blocked || 0);
    rulesEl.textContent = String(state.rules || 0);
    if (rebuildList === false) return;
    allowListEl.textContent = "";
    var list = state.allowlist || [];
    allowCountEl.textContent = String(list.length);
    if (list.length === 0) {
      var empty = document.createElement("li");
      empty.className = "empty";
      empty.textContent = "No allowlisted sites yet.";
      allowListEl.appendChild(empty);
      return;
    }
    list.forEach(function (domain) {
      var li = document.createElement("li");
      var label = document.createElement("span");
      label.textContent = domain;
      var remove = document.createElement("button");
      remove.type = "button";
      remove.textContent = "Remove";
      remove.addEventListener("click", function () {
        if (window.shrike) {
          window.shrike.removeAllowlist(domain);
          renderState();
        }
      });
      li.appendChild(label);
      li.appendChild(remove);
      allowListEl.appendChild(li);
    });
  }

  function addDomain() {
    allowError.textContent = "";
    var value = allowInput.value.trim();
    if (!value) return;
    if (!window.shrike) {
      allowError.textContent = "Native settings bridge is not available.";
      return;
    }
    if (!window.shrike.addAllowlist(value)) {
      allowError.textContent = "Enter a valid domain, for example example.com";
      return;
    }
    allowInput.value = "";
    renderState();
  }

  allowBtn.addEventListener("click", addDomain);
  allowInput.addEventListener("input", function () {
    allowError.textContent = "";
  });
  allowInput.addEventListener("keydown", function (event) {
    if (event.key === "Enter") {
      event.preventDefault();
      addDomain();
    }
  });

  renderState();
  setInterval(function () { renderState(false); }, 5000);
})();
