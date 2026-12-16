// L'interfaccia della pagina per gli script: window, document, elementi, eventi,
// timer. Sta sopra le funzioni native __dom.* (src/js.c). SPDX-License-Identifier: MIT
(function () {
'use strict';
const D = __dom, G = globalThis;
const wrappers = new Map();

function camelToKebab(s) { return s.replace(/[A-Z]/g, m => '-' + m.toLowerCase()); }
function kebabToCamel(s) { return s.replace(/-([a-z])/g, (_, c) => c.toUpperCase()); }

// ---------- eventi ----------
class Event {
    constructor(type, init) {
        init = init || {};
        this.type = String(type);
        this.bubbles = !!init.bubbles;
        this.cancelable = !!init.cancelable;
        this.defaultPrevented = false;
        this.target = null;
        this.currentTarget = null;
        this.timeStamp = D.now();
        this._stop = false;
        this.isTrusted = false;
    }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    stopPropagation() { this._stop = true; }
    stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
    composedPath() { const p = []; for (let n = this.target; n; n = n.parentNode) p.push(n); p.push(G); return p; }
}
class CustomEvent extends Event { constructor(t, i) { super(t, i); this.detail = i && i.detail !== undefined ? i.detail : null; } }
class MouseEvent extends Event { constructor(t, i) { super(t, i); i = i || {}; this.clientX = i.clientX || 0; this.clientY = i.clientY || 0; this.button = i.button || 0; } }
class KeyboardEvent extends Event { constructor(t, i) { super(t, i); i = i || {}; this.key = i.key || ''; this.code = i.code || ''; } }
class FocusEvent extends Event {}
class InputEvent extends Event {}

class EventTarget {
    addEventListener(type, fn, opt) {
        if (!fn) return;
        const l = this._listeners || (this._listeners = {});
        const list = l[type] || (l[type] = []);
        if (list.some(x => x.fn === fn)) return;
        list.push({ fn, once: !!(opt && opt.once) });
    }
    removeEventListener(type, fn) {
        const list = this._listeners && this._listeners[type];
        if (list) { const i = list.findIndex(x => x.fn === fn); if (i >= 0) list.splice(i, 1); }
    }
    dispatchEvent(ev) {
        if (!ev.target) ev.target = this;
        const path = [];
        for (let n = this; n; n = n.parentNode || (n === G.document ? G : null)) { path.push(n); if (n === G) break; }
        for (const n of path) {
            if (n !== this && !ev.bubbles) break;
            ev.currentTarget = n;
            fire(n, ev);
            if (ev._stop) break;
        }
        return !ev.defaultPrevented;
    }
}
function fire(n, ev) {
    const h = n['on' + ev.type];
    if (typeof h === 'function') call(h, n, ev, r => { if (r === false) ev.preventDefault(); });
    const list = n._listeners && n._listeners[ev.type];
    if (!list) return;
    for (const l of list.slice()) {
        if (l.once) n.removeEventListener(ev.type, l.fn);
        const f = typeof l.fn === 'function' ? l.fn : l.fn && l.fn.handleEvent && l.fn.handleEvent.bind(l.fn);
        if (f) call(f, n, ev);
        if (ev._stopNow) break;
    }
}
function call(f, self, arg, after) {
    try { const r = f.call(self, arg); if (after) after(r); }
    catch (e) { D.log('Errore: ' + e + (e && e.stack ? '\n' + e.stack : '')); }
}

// ---------- nodi ----------
function wrap(n) {
    if (!n) return null;
    let w = wrappers.get(n);
    if (w) return w;
    if (D.kind(n) === 3) w = new Text(n);
    else {
        const tag = D.tag(n);
        const C = tag === 'input' || tag === 'textarea' || tag === 'select' || tag === 'option' || tag === 'button' ? HTMLInputElement :
                  tag === 'form' ? HTMLFormElement : tag === 'a' ? HTMLAnchorElement :
                  tag === 'img' ? HTMLImageElement : tag === 'template' ? HTMLTemplateElement : HTMLElement;
        w = new C(n);
    }
    wrappers.set(n, w);
    return w;
}
function unwrap(x) { return x && x._n; }
function children(n) { const r = []; for (let c = D.first(n); c; c = D.next(c)) r.push(c); return r; }
function textOf(n) {
    if (D.kind(n) === 3) return D.text(n);
    let s = '';
    for (let c = D.first(n); c; c = D.next(c)) {
        const t = D.kind(c) === 1 ? D.tag(c) : '';
        if (t === 'script' || t === 'style') continue;
        s += textOf(c);
    }
    return s;
}
const VOID = new Set(['br', 'hr', 'img', 'input', 'meta', 'link', 'wbr', 'area', 'base', 'col', 'embed', 'source', 'track', 'param']);
function esc(s, attr) { s = s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;'); return attr ? s.replace(/"/g, '&quot;') : s; }
function htmlOf(n, outer) {
    if (D.kind(n) === 3) return esc(D.text(n));
    let inner = '';
    for (let c = D.first(n); c; c = D.next(c)) inner += htmlOf(c, true);
    if (!outer) return inner;
    const tag = D.tag(n);
    const at = D.attrs(n).map(([k, v]) => ' ' + k + (v !== '' ? '="' + esc(v, true) + '"' : '')).join('');
    return '<' + tag + at + '>' + (VOID.has(tag) ? '' : inner + '</' + tag + '>');
}
function toNodes(args) {
    return args.map(a => typeof a === 'string' ? G.document.createTextNode(a) : a);
}

class Node extends EventTarget {
    constructor(n) { super(); this._n = n; }
    get nodeType() { return D.kind(this._n); }
    get nodeName() { return this.nodeType === 3 ? '#text' : D.tag(this._n).toUpperCase(); }
    get parentNode() { const p = D.parent(this._n); return p ? wrap(p) : (this._n === 1 ? G.document : null); }
    get parentElement() { const p = D.parent(this._n); return p ? wrap(p) : null; }
    get firstChild() { return wrap(D.first(this._n)); }
    get lastChild() { return wrap(D.last(this._n)); }
    get nextSibling() { return wrap(D.next(this._n)); }
    get previousSibling() { return wrap(D.prev(this._n)); }
    get childNodes() { return children(this._n).map(wrap); }
    get ownerDocument() { return G.document; }
    get isConnected() { let n = this._n; while (n && n !== 1) n = D.parent(n); return n === 1; }
    get textContent() { return textOf(this._n); }
    set textContent(v) { D.setText(this._n, v == null ? '' : String(v)); }
    get nodeValue() { return this.nodeType === 3 ? D.text(this._n) : null; }
    hasChildNodes() { return !!D.first(this._n); }
    contains(o) { if (!o) return false; for (let n = o._n; n; n = D.parent(n)) if (n === this._n) return true; return false; }
    appendChild(c) { if (c instanceof DocumentFragment) { c.childNodes.forEach(x => this.appendChild(x)); return c; } D.insert(this._n, c._n, 0); return c; }
    insertBefore(c, ref) { if (c instanceof DocumentFragment) { c.childNodes.forEach(x => this.insertBefore(x, ref)); return c; } D.insert(this._n, c._n, ref ? ref._n : 0); return c; }
    removeChild(c) { D.remove(c._n); return c; }
    replaceChild(nw, old) { this.insertBefore(nw, old); D.remove(old._n); return old; }
    cloneNode(deep) {
        if (this.nodeType === 3) return G.document.createTextNode(this.textContent);
        const e = G.document.createElement(D.tag(this._n));
        for (const [k, v] of D.attrs(this._n)) D.setAttr(e._n, k, v);
        if (deep) for (const c of this.childNodes) e.appendChild(c.cloneNode(true));
        return e;
    }
    remove() { D.remove(this._n); }
    isSameNode(o) { return o === this; }
    compareDocumentPosition(o) { return this.contains(o) ? 20 : 2; }
    getRootNode() { return this.isConnected ? G.document : this; }
}
class Text extends Node {
    get data() { return D.text(this._n); }
    set data(v) { D.setText(this._n, String(v)); }
    get wholeText() { return this.data; }
    get length() { return this.data.length; }
}
class Comment extends Node {}
class DocumentFragment extends Node {
    constructor() { super(D.create('template')); }
    get childNodes() { return children(this._n).map(wrap); }
    querySelector(s) { return wrap(D.select(s, this._n, 1)[0]); }
    querySelectorAll(s) { return D.select(s, this._n).map(wrap); }
}

class ClassList {
    constructor(el) { this._el = el; }
    _get() { return (this._el.getAttribute('class') || '').split(/\s+/).filter(Boolean); }
    _set(l) { this._el.setAttribute('class', l.join(' ')); }
    get length() { return this._get().length; }
    get value() { return this._get().join(' '); }
    item(i) { return this._get()[i] || null; }
    contains(c) { return this._get().includes(c); }
    add(...c) { const l = this._get(); for (const x of c) if (!l.includes(x)) l.push(x); this._set(l); }
    remove(...c) { this._set(this._get().filter(x => !c.includes(x))); }
    toggle(c, force) { const has = this.contains(c), want = force === undefined ? !has : !!force; if (want !== has) want ? this.add(c) : this.remove(c); return want; }
    replace(a, b) { if (!this.contains(a)) return false; this._set(this._get().map(x => x === a ? b : x)); return true; }
    forEach(f) { this._get().forEach(f); }
    [Symbol.iterator]() { return this._get()[Symbol.iterator](); }
    toString() { return this.value; }
}

function styleProxy(el) {
    const read = () => {
        const o = {};
        for (const d of (el.getAttribute('style') || '').split(';')) {
            const i = d.indexOf(':');
            if (i > 0) o[d.slice(0, i).trim().toLowerCase()] = d.slice(i + 1).trim();
        }
        return o;
    };
    const write = o => {
        const s = Object.entries(o).filter(([, v]) => v !== '' && v != null).map(([k, v]) => k + ': ' + v).join('; ');
        D.setAttr(el._n, 'style', s || null);
    };
    const api = {
        setProperty(k, v) { const o = read(); o[k] = String(v); write(o); },
        removeProperty(k) { const o = read(); const v = o[k] || ''; delete o[k]; write(o); return v; },
        getPropertyValue(k) { return read()[k] || ''; },
    };
    return new Proxy(api, {
        get(t, k) {
            if (typeof k !== 'string') return undefined;
            if (k in api) return api[k];
            if (k === 'cssText') return el.getAttribute('style') || '';
            if (k === 'length') return Object.keys(read()).length;
            return read()[camelToKebab(k)] || '';
        },
        set(t, k, v) {
            if (k === 'cssText') { D.setAttr(el._n, 'style', String(v) || null); return true; }
            const o = read();
            o[camelToKebab(String(k))] = v == null ? '' : String(v);
            write(o);
            return true;
        },
    });
}

class Element extends Node {
    get tagName() { return D.tag(this._n).toUpperCase(); }
    get localName() { return D.tag(this._n); }
    get id() { return this.getAttribute('id') || ''; }
    set id(v) { this.setAttribute('id', v); }
    get className() { return this.getAttribute('class') || ''; }
    set className(v) { this.setAttribute('class', v); }
    get classList() { return new ClassList(this); }
    get style() { return styleProxy(this); }
    get dataset() {
        const el = this;
        return new Proxy({}, {
            get(t, k) { const v = typeof k === 'string' ? el.getAttribute('data-' + camelToKebab(k)) : null; return v === null ? undefined : v; },
            set(t, k, v) { el.setAttribute('data-' + camelToKebab(String(k)), v); return true; },
            has(t, k) { return el.hasAttribute('data-' + camelToKebab(String(k))); },
            ownKeys() { return D.attrs(el._n).filter(([k]) => k.startsWith('data-')).map(([k]) => kebabToCamel(k.slice(5))); },
            getOwnPropertyDescriptor(t, k) { const v = el.getAttribute('data-' + camelToKebab(String(k))); return v === null ? undefined : { value: v, enumerable: true, configurable: true }; },
        });
    }
    get attributes() { return D.attrs(this._n).map(([name, value]) => ({ name, value, nodeName: name, nodeValue: value })); }
    getAttribute(k) { return D.attr(this._n, String(k)); }
    setAttribute(k, v) { D.setAttr(this._n, String(k).toLowerCase(), String(v)); }
    removeAttribute(k) { D.setAttr(this._n, String(k), null); }
    hasAttribute(k) { return D.attr(this._n, String(k)) !== null; }
    toggleAttribute(k, f) { const h = this.hasAttribute(k), w = f === undefined ? !h : !!f; if (w) this.setAttribute(k, ''); else this.removeAttribute(k); return w; }
    getAttributeNames() { return D.attrs(this._n).map(([k]) => k); }
    get children() { return children(this._n).filter(c => D.kind(c) === 1).map(wrap); }
    get childElementCount() { return this.children.length; }
    get firstElementChild() { return this.children[0] || null; }
    get lastElementChild() { const c = this.children; return c[c.length - 1] || null; }
    get nextElementSibling() { let n = D.next(this._n); while (n && D.kind(n) !== 1) n = D.next(n); return wrap(n); }
    get previousElementSibling() { let n = D.prev(this._n); while (n && D.kind(n) !== 1) n = D.prev(n); return wrap(n); }
    get innerHTML() { return htmlOf(this._n, false); }
    set innerHTML(v) { D.setHTML(this._n, String(v)); }
    get outerHTML() { return htmlOf(this._n, true); }
    set outerHTML(v) { const t = G.document.createElement('div'); t.innerHTML = v; const p = this.parentNode; for (const c of t.childNodes) p.insertBefore(c, this); this.remove(); }
    get innerText() { return this.textContent; }
    set innerText(v) { this.textContent = v; }
    get hidden() { return this.hasAttribute('hidden'); }
    set hidden(v) { this.toggleAttribute('hidden', !!v); }
    get tabIndex() { return +(this.getAttribute('tabindex') || -1); }
    set tabIndex(v) { this.setAttribute('tabindex', v); }
    querySelector(s) { return wrap(D.select(s, this._n, 1)[0]); }
    querySelectorAll(s) { return D.select(s, this._n).map(wrap); }
    getElementsByTagName(t) { return D.select(t === '*' ? '*' : t, this._n).map(wrap); }
    getElementsByClassName(c) { return D.select(c.trim().split(/\s+/).map(x => '.' + x).join(''), this._n).map(wrap); }
    matches(s) { return D.select(s, 0).includes(this._n); }
    closest(s) { const all = D.select(s, 0); for (let n = this._n; n; n = D.parent(n)) if (all.includes(n)) return wrap(n); return null; }
    append(...a) { for (const n of toNodes(a)) this.appendChild(n); }
    prepend(...a) { const f = this.firstChild; for (const n of toNodes(a)) this.insertBefore(n, f); }
    before(...a) { const p = this.parentNode; if (p) for (const n of toNodes(a)) p.insertBefore(n, this); }
    after(...a) { const p = this.parentNode, nx = this.nextSibling; if (p) for (const n of toNodes(a)) p.insertBefore(n, nx); }
    replaceWith(...a) { this.before(...a); this.remove(); }
    replaceChildren(...a) { while (this.firstChild) this.firstChild.remove(); this.append(...a); }
    insertAdjacentHTML(pos, html) {
        const t = G.document.createElement('div');
        t.innerHTML = html;
        const nodes = t.childNodes;
        pos = String(pos).toLowerCase();
        if (pos === 'beforebegin') this.before(...nodes);
        else if (pos === 'afterbegin') this.prepend(...nodes);
        else if (pos === 'beforeend') this.append(...nodes);
        else if (pos === 'afterend') this.after(...nodes);
    }
    insertAdjacentElement(pos, el) { pos = String(pos).toLowerCase(); if (pos === 'beforebegin') this.before(el); else if (pos === 'afterbegin') this.prepend(el); else if (pos === 'afterend') this.after(el); else this.append(el); return el; }
    insertAdjacentText(pos, s) { this.insertAdjacentElement(pos, G.document.createTextNode(s)); }
    getBoundingClientRect() {
        const [x, y, w, h] = D.rect(this._n), sy = G.scrollY || 0;
        return { x, y: y - sy, left: x, top: y - sy, width: w, height: h, right: x + w, bottom: y - sy + h, toJSON() { return this; } };
    }
    getClientRects() { return [this.getBoundingClientRect()]; }
    get offsetWidth() { return D.rect(this._n)[2]; }
    get offsetHeight() { return D.rect(this._n)[3]; }
    get offsetLeft() { return D.rect(this._n)[0]; }
    get offsetTop() { return D.rect(this._n)[1]; }
    get clientWidth() { return this.offsetWidth; }
    get clientHeight() { return this.offsetHeight; }
    get scrollWidth() { return this.offsetWidth; }
    get scrollHeight() { return this.offsetHeight; }
    get offsetParent() { return this.parentElement; }
    scrollIntoView() {}
    scrollTo() {}
    focus() {}
    blur() {}
    click() { this.dispatchEvent(new MouseEvent('click', { bubbles: true, cancelable: true })); }
    attachShadow() { return this; }
    animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {}, addEventListener() {} }; }
}
class HTMLElement extends Element {}
class HTMLAnchorElement extends HTMLElement {
    get href() { const h = this.getAttribute('href'); return h === null ? '' : new URLish(h, D.url()).href; }
    set href(v) { this.setAttribute('href', v); }
}
class HTMLImageElement extends HTMLElement {
    get complete() { return true; }
    get naturalWidth() { return this.offsetWidth; }
    get naturalHeight() { return this.offsetHeight; }
}
// campi: quelli della pagina hanno il valore nel browser (D.field*), quelli creati dagli script lo tengono qui
class HTMLInputElement extends HTMLElement {
    get value() {
        const v = D.fieldGet(this._n);
        if (v !== null) return v;
        if ('_value' in this) return this._value;
        const a = this.getAttribute('value');
        if (a !== null) return a;
        if (this.type === 'checkbox' || this.type === 'radio') return 'on';
        const t = D.tag(this._n);
        if (t === 'select') { const o = this.options[this.selectedIndex]; return o ? o.value : ''; }
        return t === 'textarea' || t === 'option' ? this.textContent : '';
    }
    set value(v) { v = v == null ? '' : String(v); if (D.fieldGet(this._n) !== null) D.fieldSet(this._n, v); else this._value = v; }
    get checked() { const c = D.checked(this._n); return c !== null ? c : '_checked' in this ? this._checked : this.hasAttribute('checked'); }
    set checked(v) { if (D.checked(this._n, !!v) === null) this._checked = !!v; }
    get defaultValue() { return this.getAttribute('value') || ''; }
    set defaultValue(v) { this.setAttribute('value', v); }
    get defaultChecked() { return this.hasAttribute('checked'); }
    set defaultChecked(v) { this.toggleAttribute('checked', !!v); }
    get type() { return (this.getAttribute('type') || (D.tag(this._n) === 'input' ? 'text' : D.tag(this._n) === 'button' ? 'submit' : D.tag(this._n))).toLowerCase(); }
    set type(v) { this.setAttribute('type', v); }
    get selected() { return '_selected' in this ? this._selected : this.hasAttribute('selected'); }
    set selected(v) { this._selected = !!v; }
    get selectedIndex() { const o = this.querySelectorAll('option'); const i = o.findIndex(x => x.selected); return i < 0 && o.length ? 0 : i; }
    set selectedIndex(i) { this.querySelectorAll('option').forEach((o, k) => { o.selected = k === i; }); }
    get options() { return this.querySelectorAll('option'); }
    get labels() { return []; }
    get validity() { return { valid: true, valueMissing: false, typeMismatch: false }; }
    get validationMessage() { return ''; }
    get willValidate() { return true; }
    get form() { return this.closest('form'); }
    select() {}
    setSelectionRange() {}
    checkValidity() { return true; }
    reportValidity() { return true; }
    setCustomValidity() {}
}
// attributi che si leggono e scrivono come proprieta' (el.href, el.lang, ...)
for (const [prop, attr] of [['lang'], ['dir'], ['title'], ['name'], ['placeholder'], ['alt'], ['rel'], ['target'], ['src'],
        ['width'], ['height'], ['htmlFor', 'for'], ['accessKey', 'accesskey'], ['autocomplete'], ['min'], ['max'], ['step'],
        ['pattern'], ['accept'], ['action'], ['method'], ['enctype'], ['download'], ['hreflang'], ['media'], ['sizes'], ['srcset'],
        ['crossOrigin', 'crossorigin'], ['referrerPolicy', 'referrerpolicy'], ['loading'], ['decoding'], ['role'], ['slot'],
        ['inputMode', 'inputmode'], ['enterKeyHint', 'enterkeyhint'], ['contentEditable', 'contenteditable'], ['draggable'],
        ['spellcheck'], ['translate'], ['nonce'], ['integrity'], ['charset'], ['content'], ['httpEquiv', 'http-equiv'],
        ['colSpan', 'colspan'], ['rowSpan', 'rowspan'], ['label'], ['maxLength', 'maxlength'], ['minLength', 'minlength'], ['rows'], ['cols']]) {
    const a = attr || prop.toLowerCase();
    if (Object.getOwnPropertyDescriptor(HTMLElement.prototype, prop)) continue;
    Object.defineProperty(HTMLElement.prototype, prop, {
        get() { return this.getAttribute(a) || ''; },
        set(v) { this.setAttribute(a, v); },
        configurable: true,
    });
}
for (const prop of ['required', 'readOnly', 'multiple', 'autofocus', 'async', 'defer', 'noValidate', 'open', 'controls', 'autoplay', 'loop', 'muted', 'inert', 'isMap', 'noModule']) {
    const a = prop.toLowerCase();
    Object.defineProperty(HTMLElement.prototype, prop, {
        get() { return this.hasAttribute(a); },
        set(v) { this.toggleAttribute(a, !!v); },
        configurable: true,
    });
}
Object.defineProperty(HTMLElement.prototype, 'disabled', {
    get() { return this.hasAttribute('disabled'); }, set(v) { this.toggleAttribute('disabled', !!v); }, configurable: true });
Object.defineProperty(HTMLElement.prototype, 'text', {
    get() { return this.textContent; }, set(v) { this.textContent = v; }, configurable: true });

class HTMLFormElement extends HTMLElement {
    get elements() { return this.querySelectorAll('input,select,textarea,button'); }
    get action() { return this.getAttribute('action') || D.url(); }
    set action(v) { this.setAttribute('action', v); }
    get method() { return (this.getAttribute('method') || 'get').toLowerCase(); }
    set method(v) { this.setAttribute('method', v); }
    submit() { this.requestSubmit(); }
    requestSubmit() {
        const ev = new Event('submit', { bubbles: true, cancelable: true });
        if (!this.dispatchEvent(ev)) return;
        const q = this.elements.filter(e => e.name && !e.disabled && (!['checkbox', 'radio'].includes(e.type) || e.checked) && e.type !== 'submit')
            .map(e => encodeURIComponent(e.name) + '=' + encodeURIComponent(e.value)).join('&');
        if (this.method === 'get') D.navigate(this.action.split('?')[0] + '?' + q);
        else D.log('Invio con POST da script: non ancora supportato');
    }
    reset() {}
    checkValidity() { return true; }
    reportValidity() { return true; }
}
class HTMLTemplateElement extends HTMLElement {
    get content() { const f = new DocumentFragment(); f.innerHTML = this.innerHTML; return f; }
}
Object.defineProperty(DocumentFragment.prototype, 'innerHTML', { set(v) { D.setHTML(this._n, String(v)); }, get() { return htmlOf(this._n, false); } });

// ---------- indirizzi ----------
class URLish {
    constructor(u, base) {
        u = String(u);
        const abs = /^[a-z][a-z0-9+.-]*:/i.test(u);
        if (!abs) {
            if (base === undefined) throw new TypeError('Invalid URL: ' + u);
            const b = new URLish(base);
            if (u.startsWith('//')) u = b.protocol + u;
            else if (u.startsWith('/')) u = b.origin + u;
            else if (u.startsWith('?')) u = b.origin + b.pathname + u;
            else if (u.startsWith('#')) u = b.origin + b.pathname + b.search + u;
            else u = b.origin + b.pathname.replace(/[^/]*$/, '') + u;
        }
        const m = /^([a-z][a-z0-9+.-]*:)(?:\/\/([^/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(u) || [];
        this.protocol = (m[1] || '').toLowerCase();
        this.host = m[2] || '';
        let path = m[3] || '/';
        const parts = [];
        for (const p of path.split('/')) { if (p === '..') parts.pop(); else if (p !== '.') parts.push(p); }
        this.pathname = parts.join('/') || '/';
        if (!this.pathname.startsWith('/') && this.host) this.pathname = '/' + this.pathname;
        this.search = m[4] && m[4] !== '?' ? m[4] : '';
        this.hash = m[5] && m[5] !== '#' ? m[5] : '';
    }
    get hostname() { return this.host.replace(/:\d+$/, ''); }
    get port() { const m = /:(\d+)$/.exec(this.host); return m ? m[1] : ''; }
    get origin() { return this.protocol + '//' + this.host; }
    get href() { return this.origin + this.pathname + this.search + this.hash; }
    set href(v) { Object.assign(this, new URLish(v)); }
    get searchParams() { const self = this; const p = new URLSearchParams(this.search); p._owner = self; return p; }
    toString() { return this.href; }
    toJSON() { return this.href; }
}
class URLSearchParams {
    constructor(init) {
        this._l = [];
        if (typeof init === 'string') {
            for (const part of init.replace(/^\?/, '').split('&')) if (part) {
                const i = part.indexOf('='), dec = s => decodeURIComponent(s.replace(/\+/g, ' '));
                this._l.push(i < 0 ? [dec(part), ''] : [dec(part.slice(0, i)), dec(part.slice(i + 1))]);
            }
        } else if (init && typeof init === 'object') for (const [k, v] of Array.isArray(init) ? init : Object.entries(init)) this._l.push([String(k), String(v)]);
    }
    get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; }
    getAll(k) { return this._l.filter(x => x[0] === k).map(x => x[1]); }
    has(k) { return this._l.some(x => x[0] === k); }
    set(k, v) { this.delete(k); this._l.push([k, String(v)]); this._sync(); }
    append(k, v) { this._l.push([k, String(v)]); this._sync(); }
    delete(k) { this._l = this._l.filter(x => x[0] !== k); this._sync(); }
    _sync() { if (this._owner) this._owner.search = this._l.length ? '?' + this.toString() : ''; }
    forEach(f) { this._l.forEach(([k, v]) => f(v, k, this)); }
    keys() { return this._l.map(x => x[0])[Symbol.iterator](); }
    values() { return this._l.map(x => x[1])[Symbol.iterator](); }
    entries() { return this._l.map(x => x.slice())[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); }
    toString() { return this._l.map(([k, v]) => encodeURIComponent(k) + '=' + encodeURIComponent(v)).join('&'); }
}

// ---------- documento ----------
class Document extends Node {
    constructor() { super(0); this.readyState = 'loading'; }
    get nodeType() { return 9; }
    get nodeName() { return '#document'; }
    get parentNode() { return null; }
    get documentElement() { return wrap(1); }
    get head() { return wrap(D.select('head', 0, 1)[0]); }
    get body() { return wrap(D.select('body', 0, 1)[0]) || wrap(1); }
    get firstChild() { return wrap(1); }
    get childNodes() { return [wrap(1)]; }
    get children() { return [wrap(1)]; }
    get title() { return D.title(); }
    set title(v) { D.title(String(v)); }
    get cookie() { return D.cookie(); }
    set cookie(v) { D.cookie(String(v)); }
    get URL() { return D.url(); }
    get documentURI() { return D.url(); }
    get referrer() { return ''; }
    get domain() { return new URLish(D.url()).hostname; }
    get location() { return G.location; }
    get defaultView() { return G; }
    get visibilityState() { return 'visible'; }
    get hidden() { return false; }
    get activeElement() { return this.body; }
    get characterSet() { return 'UTF-8'; }
    get compatMode() { return 'CSS1Compat'; }
    get scrollingElement() { return this.documentElement; }
    get forms() { return this.querySelectorAll('form'); }
    get links() { return this.querySelectorAll('a[href]'); }
    get images() { return this.querySelectorAll('img'); }
    get scripts() { return this.querySelectorAll('script'); }
    get currentScript() { return null; }
    getElementById(id) { return wrap(D.byId(String(id))); }
    getElementsByTagName(t) { return D.select(t, 0).map(wrap); }
    getElementsByClassName(c) { return D.select(c.trim().split(/\s+/).map(x => '.' + x).join(''), 0).map(wrap); }
    getElementsByName(n) { return D.select('[name="' + n + '"]', 0).map(wrap); }
    querySelector(s) { return wrap(D.select(s, 0, 1)[0]); }
    querySelectorAll(s) { return D.select(s, 0).map(wrap); }
    createElement(t) { return wrap(D.create(String(t))); }
    createElementNS(ns, t) { return this.createElement(String(t).replace(/^.*:/, '')); }
    createTextNode(s) { return wrap(D.createText(String(s))); }
    createComment() { return wrap(D.createText('')); }
    createDocumentFragment() { return new DocumentFragment(); }
    createEvent() { const e = new Event(''); e.initEvent = function (t, b, c) { this.type = t; this.bubbles = b; this.cancelable = c; }; return e; }
    createRange() { return { selectNodeContents() {}, setStart() {}, setEnd() {}, collapse() {}, getBoundingClientRect() { return { top: 0, left: 0, width: 0, height: 0 }; }, createContextualFragment(h) { const f = new DocumentFragment(); f.innerHTML = h; return f; } }; }
    createTreeWalker(root) { const all = [root, ...root.querySelectorAll('*')]; let i = 0; return { currentNode: root, nextNode() { return (this.currentNode = all[++i] || null); } }; }
    importNode(n, deep) { return n.cloneNode(deep); }
    adoptNode(n) { return n; }
    get implementation() { return implementation; }
    hasFocus() { return true; }
    execCommand() { return false; }
    getSelection() { return { rangeCount: 0, removeAllRanges() {}, addRange() {}, toString() { return ''; } }; }
    elementFromPoint() { return this.body; }
    write(h) { const b = this.body; if (b) b.insertAdjacentHTML('beforeend', h); }
    writeln(h) { this.write(h + '\n'); }
    open() {}
    close() {}
}

// documenti a parte (DOMParser, jQuery.parseHTML): un albero staccato dalla pagina
function detachedDocument(title) {
    const html = G.document.createElement('html'), head = G.document.createElement('head'), body = G.document.createElement('body');
    html.append(head, body);
    if (title) { const t = G.document.createElement('title'); t.textContent = title; head.append(t); }
    const doc = Object.create(G.document);
    Object.defineProperties(doc, {
        documentElement: { value: html }, head: { value: head }, body: { value: body },
        querySelector: { value: s => html.querySelector(s) }, querySelectorAll: { value: s => html.querySelectorAll(s) },
        getElementById: { value: id => html.querySelector('#' + CSS.escape(id)) },
        getElementsByTagName: { value: t => html.getElementsByTagName(t) },
        title: { get: () => (html.querySelector('title') || { textContent: '' }).textContent },
    });
    return doc;
}
const implementation = { createHTMLDocument: detachedDocument, hasFeature: () => true, createDocument: () => detachedDocument() };
class DOMParser {
    parseFromString(s) {
        const d = detachedDocument();
        const m = /<body[^>]*>([\s\S]*)<\/body>/i.exec(s), h = /<head[^>]*>([\s\S]*)<\/head>/i.exec(s);
        if (h) d.head.innerHTML = h[1];
        d.body.innerHTML = m ? m[1] : s.replace(/<\/?(html|head|body)[^>]*>/gi, '');
        return d;
    }
}

// ---------- finestra ----------
const timers = new Map();
let timerSeq = 0;
function armTimers() { let next = -1; for (const t of timers.values()) if (next < 0 || t.at < next) next = t.at; D.timer(next); }
function addTimer(fn, ms, args, repeat) {
    const id = ++timerSeq;
    ms = Math.max(0, +ms || 0);
    if (typeof fn === 'string') { const code = fn; fn = () => (0, eval)(code); }
    timers.set(id, { fn, args, at: D.now() + Math.max(ms, 4), every: repeat ? Math.max(ms, 10) : 0 });
    armTimers();
    return id;
}
G.setTimeout = (fn, ms, ...a) => addTimer(fn, ms, a, false);
G.setInterval = (fn, ms, ...a) => addTimer(fn, ms, a, true);
G.clearTimeout = G.clearInterval = id => { timers.delete(id); armTimers(); };
G.requestAnimationFrame = fn => addTimer(() => fn(D.now()), 16, [], false);
G.cancelAnimationFrame = G.clearTimeout;
G.requestIdleCallback = fn => addTimer(() => fn({ didTimeout: false, timeRemaining: () => 10 }), 30, [], false);
G.cancelIdleCallback = G.clearTimeout;
G.queueMicrotask = fn => Promise.resolve().then(fn);

const store = () => {
    const m = new Map();
    return new Proxy({
        getItem: k => m.has(String(k)) ? m.get(String(k)) : null,
        setItem: (k, v) => { m.set(String(k), String(v)); },
        removeItem: k => { m.delete(String(k)); },
        clear: () => m.clear(),
        key: i => [...m.keys()][i] || null,
        get length() { return m.size; },
    }, {
        get(t, k) { return k in t ? t[k] : (typeof k === 'string' && m.has(k) ? m.get(k) : undefined); },
        set(t, k, v) { m.set(String(k), String(v)); return true; },
    });
};

const location = {
    get href() { return D.url(); }, set href(v) { D.navigate(String(v)); },
    get protocol() { return new URLish(D.url()).protocol; }, get host() { return new URLish(D.url()).host; },
    get hostname() { return new URLish(D.url()).hostname; }, get port() { return new URLish(D.url()).port; },
    get pathname() { return new URLish(D.url()).pathname; }, get search() { return new URLish(D.url()).search; },
    get hash() { return new URLish(D.url()).hash; }, set hash(v) {},
    get origin() { return new URLish(D.url()).origin; },
    assign(u) { D.navigate(String(u)); }, replace(u) { D.navigate(String(u)); }, reload() { D.navigate(D.url()); },
    toString() { return D.url(); },
};

const document = new Document();
const consoleOut = level => (...a) => D.log((level ? level + ': ' : '') + a.map(x => {
    if (typeof x === 'string') return x;
    if (x instanceof Error) return x.name + ': ' + x.message;
    try { return JSON.stringify(x); } catch (e) { return String(x); }
}).join(' '));

Object.assign(G, {
    window: G, self: G, globalThis: G, top: G, parent: G, frames: G, document, location,
    console: { log: consoleOut(''), info: consoleOut(''), debug: consoleOut(''), warn: consoleOut('Avviso'), error: consoleOut('Errore'),
               trace() {}, group() {}, groupCollapsed() {}, groupEnd() {}, table: consoleOut(''), time() {}, timeEnd() {}, assert(c, ...a) { if (!c) consoleOut('Assert')(...a); }, dir: consoleOut(''), count() {} },
    navigator: { userAgent: 'TiglioOS/0.12 (hobby OS)', language: 'it-IT', languages: ['it-IT', 'it', 'en'], platform: 'Tiglio', vendor: '',
                 onLine: true, cookieEnabled: true, hardwareConcurrency: 1, maxTouchPoints: 0, doNotTrack: '1',
                 sendBeacon: () => false, clipboard: { writeText: () => Promise.resolve() }, mediaDevices: undefined, serviceWorker: undefined },
    history: { length: 1, state: null, pushState(s) { this.state = s; }, replaceState(s) { this.state = s; }, back() {}, forward() {}, go() {} },
    screen: { get width() { return D.viewport()[0]; }, get height() { return D.viewport()[1]; }, availWidth: 1280, availHeight: 800, colorDepth: 24, pixelDepth: 24 },
    devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0, name: '', closed: false, isSecureContext: true,
    scrollTo() {}, scrollBy() {}, scroll() {}, focus() {}, blur() {}, print() {}, stop() {}, close() {},
    alert: m => D.log('alert: ' + m), confirm: m => { D.log('confirm: ' + m); return false; }, prompt: () => null,
    open: u => { if (u) D.navigate(String(u)); return null; },
    postMessage() {},
    getComputedStyle: el => new Proxy({}, { get(t, k) {
        if (k === 'getPropertyValue') return p => p === 'display' ? D.display(el._n) : '';
        return k === 'display' ? D.display(el._n) : k === 'visibility' ? 'visible' : '';
    } }),
    matchMedia: q => ({ matches: false, media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, onchange: null }),
    localStorage: store(), sessionStorage: store(),
    performance: { now: () => D.now(), timeOrigin: Date.now(), mark() {}, measure() {}, getEntriesByType: () => [], getEntriesByName: () => [] },
    Event, CustomEvent, MouseEvent, KeyboardEvent, FocusEvent, InputEvent, UIEvent: Event, PointerEvent: MouseEvent, TouchEvent: Event,
    ErrorEvent: Event, PopStateEvent: Event, HashChangeEvent: Event, MessageEvent: Event, ProgressEvent: Event, SubmitEvent: Event,
    EventTarget, Node, Element, HTMLElement, HTMLAnchorElement, HTMLImageElement, HTMLInputElement, HTMLFormElement,
    HTMLTemplateElement, HTMLDivElement: HTMLElement, HTMLButtonElement: HTMLInputElement, HTMLSelectElement: HTMLInputElement,
    HTMLTextAreaElement: HTMLInputElement, HTMLScriptElement: HTMLElement, HTMLIFrameElement: HTMLElement, HTMLCanvasElement: HTMLElement,
    HTMLVideoElement: HTMLElement, HTMLMediaElement: HTMLElement, SVGElement: Element, Text, Comment, Document, DocumentFragment,
    URL: URLish, URLSearchParams, DOMParser,
    CSS: { supports: () => false, escape: s => String(s).replace(/[^a-zA-Z0-9_-]/g, c => '\\' + c) },
    MutationObserver: class { observe() {} disconnect() {} takeRecords() { return []; } },
    ResizeObserver: class { observe() {} unobserve() {} disconnect() {} },
    IntersectionObserver: class { constructor(cb) { this.cb = cb; } observe(el) { const cb = this.cb; setTimeout(() => cb([{ target: el, isIntersecting: true, intersectionRatio: 1 }], this), 0); } unobserve() {} disconnect() {} takeRecords() { return []; } },
    customElements: { define() {}, get() {}, whenDefined: () => Promise.resolve() },
    atob: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = '', b = 0, n = 0; for (const ch of String(s).replace(/[^A-Za-z0-9+/]/g, '')) { b = b << 6 | c.indexOf(ch); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode(b >> n & 255); } } return o; },
    btoa: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = ''; s = String(s); for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), d = s.charCodeAt(i + 2), v = a << 16 | (b || 0) << 8 | (d || 0); o += c[v >> 18 & 63] + c[v >> 12 & 63] + (i + 1 < s.length ? c[v >> 6 & 63] : '=') + (i + 2 < s.length ? c[v & 63] : '='); } return o; },
    fetch: () => Promise.reject(new TypeError('fetch: non ancora disponibile in Tiglio')),
    XMLHttpRequest: class { open() {} send() { if (this.onerror) setTimeout(() => this.onerror(new Event('error')), 0); } setRequestHeader() {} abort() {} addEventListener(t, f) { this['on' + t] = f; } },
});
for (const [k, i] of [['innerWidth', 0], ['outerWidth', 0], ['innerHeight', 1], ['outerHeight', 1]])
    Object.defineProperty(G, k, { get: () => D.viewport()[i], configurable: true });
for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) G[k] = EventTarget.prototype[k];

// ---------- chiamate dal browser ----------
G.__tiglio = {
    ready() {
        document.readyState = 'interactive';
        document.dispatchEvent(new Event('readystatechange'));
        document.dispatchEvent(new Event('DOMContentLoaded', { bubbles: true }));
        document.readyState = 'complete';
        document.dispatchEvent(new Event('readystatechange'));
        G.dispatchEvent(new Event('load'));
        G.dispatchEvent(new Event('pageshow'));
    },
    click(n) {
        const el = wrap(n);
        const ev = new MouseEvent('click', { bubbles: true, cancelable: true });
        ev.isTrusted = true;
        el.dispatchEvent(ev);
        G.__tiglio_prevented = ev.defaultPrevented;
    },
    submit(n) {
        const ev = new Event('submit', { bubbles: true, cancelable: true });
        ev.isTrusted = true;
        wrap(n).dispatchEvent(ev);
        G.__tiglio_prevented = ev.defaultPrevented;
    },
    tick() {
        const now = D.now();
        for (const [id, t] of [...timers]) {
            if (t.at > now || !timers.has(id)) continue;
            if (t.every) t.at = now + t.every; else timers.delete(id);
            call(() => t.fn.apply(G, t.args || []), G);
        }
        armTimers();
    },
};
})();
