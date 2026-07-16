#include "macro.h"
#include <cstdio>

namespace scl {

/// Mapping from gensym base names (e.g. "x") to generated names (e.g. "x_G0").
/// Scoped per macro expansion so each call gets fresh mappings.
using GensymMap = std::unordered_map<std::string, std::string>;

/// Resolve auto-gensym atoms: any atom ending in '#' maps to a unique name.
/// Within a single expansion, the same base# maps to the same generated name.
static SExpr resolve_gensyms(const SExpr& expr, GensymMap& gsm, int& counter) {
    if (expr.type == SExprType::Atom && expr.value.size() > 1 &&
        expr.value.back() == '#') {
        std::string base = expr.value.substr(0, expr.value.size() - 1);
        auto it = gsm.find(base);
        if (it != gsm.end()) {
            return make_atom(it->second, expr.loc);
        }
        std::string gen = base + "_G" + std::to_string(counter++);
        gsm[base] = gen;
        return make_atom(gen, expr.loc);
    }

    if (expr.children.empty()) {
        return expr;
    }

    std::vector<SExpr> new_children;
    new_children.reserve(expr.children.size());
    for (const auto& child : expr.children) {
        new_children.push_back(resolve_gensyms(child, gsm, counter));
    }
    SExpr result = expr;
    result.children = std::move(new_children);
    return result;
}

/// Substitute parameter references in a macro body with argument values.
/// Recursively processes all nested forms.
static SExpr substitute(const SExpr& body,
                        const std::unordered_map<std::string, SExpr>& bindings) {
    if (body.type == SExprType::Atom) {
        auto it = bindings.find(body.value);
        if (it != bindings.end()) {
            return it->second;
        }
        return body;
    }

    if (body.children.empty()) {
        return body;
    }

    std::vector<SExpr> new_children;
    new_children.reserve(body.children.size());
    for (const auto& child : body.children) {
        new_children.push_back(substitute(child, bindings));
    }
    SExpr result = body;
    result.children = std::move(new_children);
    return result;
}

/// Forward declaration for recursive expansion.
static SExpr expand_one(const SExpr& form, ExpanderState& state, int depth);

/// Expand a macro call: bind params, substitute, resolve gensyms, recurse.
static SExpr expand_macro(const MacroDef& macro, const SExpr& call,
                          ExpanderState& state, int depth) {
    std::unordered_map<std::string, SExpr> bindings;
    // Bind each parameter to its corresponding argument (skip the macro name).
    for (size_t i = 0; i < macro.params.size(); i++) {
        if (i + 1 < call.children.size()) {
            bindings[macro.params[i]] = call.children[i + 1];
        } else {
            bindings[macro.params[i]] = make_nil(call.loc);
        }
    }

    SExpr expanded = substitute(macro.body, bindings);

    GensymMap gsm;
    expanded = resolve_gensyms(expanded, gsm, state.gensym_counter);

    return expand_one(expanded, state, depth + 1);
}

/// Process a defmacro form: register the macro, return an empty sentinel.
/// Expected shape: (defmacro name [params...] body)
static SExpr process_defmacro(const SExpr& form, ExpanderState& state) {
    if (form.children.size() < 4) {
        std::fprintf(stderr, "defmacro: expected (defmacro name [params] body)\n");
        return form;
    }

    MacroDef def;
    def.name = form.children[1].value;

    const auto& param_vec = form.children[2];
    if (param_vec.type == SExprType::Vector || param_vec.type == SExprType::List) {
        for (const auto& p : param_vec.children) {
            def.params.push_back(p.value);
        }
    }

    def.body = form.children[3];
    state.macros[def.name] = def;

    // Return a nil sentinel that expand_all will filter out.
    SExpr sentinel;
    sentinel.type = SExprType::Nil;
    sentinel.value = "__defmacro_removed__";
    return sentinel;
}

/// Process a defn form: extract docstring if present.
/// Shape with docstring:    (defn name "docstring" [args] body...)
/// Shape without docstring: (defn name [args] body...)
static SExpr process_defn(const SExpr& form, ExpanderState& state, int depth) {
    if (form.children.size() >= 4) {
        const auto& name_expr = form.children[1];
        const auto& maybe_doc = form.children[2];

        if (maybe_doc.type == SExprType::String) {
            state.docstrings[name_expr.value] = maybe_doc.value;
        }
    }

    // Recurse into children for any nested macro calls.
    std::vector<SExpr> new_children;
    new_children.reserve(form.children.size());
    for (const auto& child : form.children) {
        new_children.push_back(expand_one(child, state, depth));
    }
    SExpr result = form;
    result.children = std::move(new_children);
    return result;
}

/// Expand a single form. Handles defmacro, defn, macro calls, and recursion.
static SExpr expand_one(const SExpr& form, ExpanderState& state, int depth) {
    if (depth > MAX_EXPANSION_DEPTH) {
        std::fprintf(stderr,
                     "macro expansion depth exceeded (%d) — possible infinite recursion\n",
                     MAX_EXPANSION_DEPTH);
        return form;
    }

    // Only lists can be macro calls or special forms.
    if (form.type != SExprType::List || form.children.empty()) {
        return form;
    }

    const auto& head = form.children[0];

    // defmacro — register and remove.
    if (head.type == SExprType::Atom && head.value == "defmacro") {
        return process_defmacro(form, state);
    }

    // defn — extract docstring, then recurse.
    if (head.type == SExprType::Atom && head.value == "defn") {
        return process_defn(form, state, depth);
    }

    // Macro call — expand.
    if (head.type == SExprType::Atom) {
        auto it = state.macros.find(head.value);
        if (it != state.macros.end()) {
            return expand_macro(it->second, form, state, depth);
        }
    }

    // Not a macro call — recurse into children.
    std::vector<SExpr> new_children;
    new_children.reserve(form.children.size());
    for (const auto& child : form.children) {
        new_children.push_back(expand_one(child, state, depth));
    }
    SExpr result = form;
    result.children = std::move(new_children);
    return result;
}

std::vector<SExpr> expand_all(const std::vector<SExpr>& forms, ExpanderState& state) {
    std::vector<SExpr> output;
    output.reserve(forms.size());
    for (const auto& form : forms) {
        SExpr expanded = expand_one(form, state, 0);
        // Filter out defmacro sentinels.
        if (expanded.type == SExprType::Nil &&
            expanded.value == "__defmacro_removed__") {
            continue;
        }
        output.push_back(std::move(expanded));
    }
    return output;
}

} // namespace scl
