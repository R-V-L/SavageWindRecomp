#!/usr/bin/env python3
"""Translate the restricted patches.py DSL into the C++ patch implementation."""
import ast
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
source = (ROOT / 'patches.py').read_text()
tree = ast.parse(source)
functions = {n.name: n for n in tree.body if isinstance(n, ast.FunctionDef)}
globals_ = {}
for node in tree.body:
    if isinstance(node, ast.Assign):
        for target in node.targets:
            if isinstance(target, ast.Name) and target.id not in ('PATCHES', 'SHARED'):
                globals_[target.id] = node.value
table = next(n.value for n in tree.body if isinstance(n, ast.Assign)
             and any(isinstance(t, ast.Name) and t.id == 'PATCHES' for t in n.targets))

shared = []
for node in tree.body:
    if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'SHARED' for t in node.targets):
        for key, value in zip(node.value.keys, node.value.values):
            if isinstance(key, ast.Call) and isinstance(key.func, ast.Name) and key.func.id == 'frozenset':
                arg = key.args[0]
            else:
                arg = key
            if isinstance(arg, ast.Tuple):
                names = [e.value for e in arg.elts]
            elif isinstance(arg, ast.List):
                names = [e.value for e in arg.elts]
            else:
                raise ValueError('unsupported SHARED key: ' + ast.dump(key))
            assert isinstance(value, ast.Name)
            shared.append((tuple(sorted(names)), value.id))

MANUAL = {'_word', '_fn', '_adrp_add_cstr', '_stale_flag_false', '_stale_target_exit',
          '_cbnz_target', 'table'}
EXPLICIT_FACTORIES = ('_frustum_load', '_cam_reverse', '_pc_map_focus', '_grass_fade')


def inner_patch(node):
    defs = [s for s in node.body if isinstance(s, ast.FunctionDef)]
    if len(defs) == 1 and any(isinstance(s, ast.Return) and isinstance(s.value, ast.Name) and
                               s.value.id == defs[0].name for s in node.body):
        return defs[0]
    return None


factories = {name: inner_patch(node) for name, node in functions.items()
             if name not in EXPLICIT_FACTORIES and name not in MANUAL and inner_patch(node)}
explicit_factories = {name: inner_patch(functions[name]) for name in EXPLICIT_FACTORIES}

IDENT_MAP = {'word': 'word_'}


def ident(name):
    return IDENT_MAP.get(name, name)


def quote(s):
    return json.dumps(s, ensure_ascii=True)


def string_expr(s):
    chunks = [s[i:i + 55] for i in range(0, len(s), 55)] or ['']
    return 'std::string(' + ('\n            '.join(quote(c) for c in chunks)) + ')'


def defaults_of(node):
    args = node.args.args
    ds = node.args.defaults
    return dict(zip((a.arg for a in args[len(args) - len(ds):]), ds)) if ds else {}


def merge_kind(a, b):
    if a is None:
        return b
    if b is None or a == b:
        return a
    if {a, b} == {'bool', 'uint64_t'}:
        return 'uint64_t'
    if 'std::optional<uint64_t>' in (a, b):
        return 'std::optional<uint64_t>'
    raise ValueError('conflicting parameter types: %s vs %s' % (a, b))


def node_kind(n):
    if isinstance(n, ast.Constant):
        v = n.value
        if isinstance(v, str):
            return 'std::string'
        if isinstance(v, bool):
            return 'bool'
        if v is None:
            return 'std::optional<uint64_t>'
        if isinstance(v, (int, float)):
            return 'uint64_t'
        return None
    if isinstance(n, ast.JoinedStr):
        return 'std::string'
    if isinstance(n, ast.IfExp):
        return merge_kind(node_kind(n.body), node_kind(n.orelse))
    if isinstance(n, ast.UnaryOp):
        return 'uint64_t'
    if isinstance(n, ast.BinOp):
        if isinstance(n.op, ast.Mod):
            return 'std::string'
        if isinstance(n.op, ast.Add):
            a, b = node_kind(n.left), node_kind(n.right)
            if a == 'std::string' or b == 'std::string':
                return 'std::string'
        return 'uint64_t'
    if isinstance(n, ast.Compare) or isinstance(n, ast.BoolOp):
        return 'bool'
    if isinstance(n, ast.Tuple):
        return 'tuple'
    if isinstance(n, ast.Subscript):
        if isinstance(n.value, ast.Attribute) and n.value.attr == 'sites':
            return 'uint64_t'
        if isinstance(n.value, ast.Constant) and isinstance(n.value.value, str):
            return 'std::string'
        if isinstance(n.value, ast.Tuple) and n.value.elts and \
                all(isinstance(e, ast.Constant) and isinstance(e.value, str) for e in n.value.elts):
            return 'std::string'
        return 'uint64_t'
    if isinstance(n, ast.Attribute):
        if n.attr in ('target',):
            return 'uint64_t'
        if n.attr == 'sc':
            return 'bool'
        return None
    if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
        name = n.func.id
        if name in ('_word', '_sub_sp', 'sext', 'adrp_page', 'int', 'next', '_cbnz_target',
                    '_stale_flag_false', '_stale_target_exit'):
            return 'uint64_t'
        if name in ('_fn', '_adrp_add_cstr'):
            return 'std::string'
        if name == 'tuple':
            return 'tuple'
        if name in functions:
            if name in factories or name in explicit_factories:
                return None
            return 'std::string'
    if isinstance(n, ast.Name):
        if n.id == 'regs':
            return 'tuple'
        if n.id in globals_:
            g = globals_[n.id]
            if isinstance(g, ast.Constant) and isinstance(g.value, (int, float)):
                return 'uint64_t'
            if isinstance(g, ast.Dict):
                return 'dict'
        return None
    return None


# Infer helper/factory argument types from all calls and defaults.
param_types = {name: {} for name in functions}
for name, node in functions.items():
    for pname, dflt in defaults_of(node).items():
        kind = node_kind(dflt)
        if kind is not None:
            param_types[name][pname] = kind

for call in ast.walk(tree):
    if not (isinstance(call, ast.Call) and isinstance(call.func, ast.Name) and call.func.id in functions):
        continue
    target = functions[call.func.id]
    params = [a.arg for a in target.args.args]
    args = list(call.args)
    if params and params[0] == 'gen':
        if args:
            args = args[1:]  # (the generator: gen in a helper, or g in a PATCHES lambda)
        params = params[1:]
    for i, arg in enumerate(args):
        if i < len(params):
            p = params[i]
            k = node_kind(arg)
            if k is not None:
                param_types[target.name][p] = merge_kind(param_types[target.name].get(p), k)
    for kw in call.keywords:
        if kw.arg in params:
            k = node_kind(kw.value)
            if k is not None:
                param_types[target.name][kw.arg] = merge_kind(param_types[target.name].get(kw.arg), k)


def param_type(fname, pname):
    kind = param_types.get(fname, {}).get(pname)
    return kind or 'uint64_t'


def param_decl(fname, pname, default=None):
    kind = param_type(fname, pname)
    name = ident(pname)
    if kind == 'std::string':
        decl = 'const std::string & ' + name
    elif kind == 'std::optional<uint64_t>':
        decl = 'std::optional<uint64_t> ' + name
    elif kind == 'bool':
        decl = 'bool ' + name
    else:
        decl = 'uint64_t ' + name
    if default is not None:
        decl += ' = ' + expr(default)
    return decl


def format_percent(fmt, right):
    if isinstance(right, ast.Tuple):
        args = list(right.elts)
    else:
        args = [right]
    parts = []
    ai = 0
    chunk = []
    i = 0
    while i < len(fmt):
        if fmt[i] != '%':
            chunk.append(fmt[i])
            i += 1
            continue
        if i + 1 >= len(fmt):
            chunk.append('%')
            i += 1
            continue
        spec = fmt[i + 1]
        i += 2
        if spec == '%':
            chunk.append('%')
            continue
        if spec == '#':
            if i >= len(fmt) or fmt[i] not in 'xX':
                raise ValueError('unsupported percent format in ' + repr(fmt))
            spec = '#' + fmt[i]
            i += 1
        if chunk:
            parts.append(string_expr(''.join(chunk)))
            chunk = []
        if ai >= len(args):
            raise ValueError('not enough percent arguments')
        arg = expr(args[ai])
        ai += 1
        if spec == 'x':
            parts.append('hex(' + arg + ').substr(2)')
        elif spec == '#x':
            parts.append('hex(' + arg + ')')
        elif spec in ('s', 'd', 'i'):
            parts.append('to_text(' + arg + ')')
        else:
            raise ValueError('unsupported percent format %' + spec + ' in ' + repr(fmt))
    if chunk:
        parts.append(string_expr(''.join(chunk)))
    if not parts:
        return string_expr('')
    if ai != len(args):
        raise ValueError('extra percent arguments')
    return '(' + ' +\n        '.join(parts) + ')'


def expr(n):
    if isinstance(n, ast.Constant):
        v = n.value
        if isinstance(v, str):
            return string_expr(v)
        if isinstance(v, bool):
            return 'true' if v else 'false'
        if v is None:
            return 'std::nullopt'
        return str(v)
    if isinstance(n, ast.Name):
        return ident(n.id)
    if isinstance(n, ast.Attribute):
        if n.attr == 'target' and isinstance(n.value, ast.Call) and isinstance(n.value.func, ast.Attribute) \
                and n.value.func.attr == 'lift' and isinstance(n.value.func.value, ast.Name) \
                and n.value.func.value.id == 'gen':
            return 'lift_target(ctx, ' + expr(n.value.args[0]) + ')'
        if n.attr == 'sc' and isinstance(n.value, ast.Name) and n.value.id == 'gen':
            return 'true'
        raise ValueError(ast.dump(n))
    if isinstance(n, ast.Subscript):
        if isinstance(n.value, ast.Attribute) and n.value.attr == 'sites':
            return 'ctx.sites.at(' + expr(n.slice) + ')'
        if isinstance(n.value, ast.Constant) and n.value.value == 'XY':
            return 'std::string(1, "XY"[' + expr(n.slice) + '])'
        if isinstance(n.value, ast.Tuple) and n.value.elts and \
                all(isinstance(e, ast.Constant) and isinstance(e.value, str) for e in n.value.elts):
            return '(std::vector<std::string>{' + ', '.join(expr(e) for e in n.value.elts) + '}[' + expr(n.slice) + '])'
        raise ValueError(ast.dump(n))
    if isinstance(n, ast.Call):
        if isinstance(n.func, ast.Name):
            name = n.func.id
            if name == 'int':
                return 'static_cast<int>(' + expr(n.args[0]) + ')'
            if name == 'next':
                expected = ('next((_word(gen, a - 4 * i) for i in range(1, 5) '
                            'if _word(gen, a - 4 * i) & 4290774015 == 4181721704))')
                if ast.unparse(n) != expected:
                    raise ValueError('unsupported next expression: ' + ast.unparse(n))
                return 'previous_aim_word(ctx, a)'
            if name in ('_word', '_fn', '_adrp_add_cstr'):
                args = [expr(x) for x in n.args if not (isinstance(x, ast.Name) and x.id == 'gen')]
                helper = {'_word': 'word', '_fn': 'patch_fn', '_adrp_add_cstr': 'adrp_add_cstr'}[name]
                return helper + '(ctx, ' + ', '.join(args) + ')'
            if name in ('adrp_page', 'sext', '_sub_sp'):
                return name + '(' + ', '.join(expr(x) for x in n.args) + ')'
            if name == 'all' and len(n.args) == 1 and isinstance(n.args[0], ast.GeneratorExp):
                ge = n.args[0]
                assert len(ge.generators) == 1
                comp = ge.generators[0]
                assert isinstance(comp.iter, ast.Call) and isinstance(comp.iter.func, ast.Name) and \
                       comp.iter.func.id == 'enumerate' and len(comp.iter.args) == 1
                seq = expr(comp.iter.args[0])
                assert isinstance(comp.target, ast.Tuple) and len(comp.target.elts) == 2 and \
                       all(isinstance(e, ast.Name) for e in comp.target.elts)
                vi = ident(comp.target.elts[0].id)
                vw = ident(comp.target.elts[1].id)
                return ('([&]() { for (size_t ' + vi + ' = 0; ' + vi + ' < ' + seq + '.size(); ++' + vi +
                        ') { auto ' + vw + ' = ' + seq + '[' + vi + ']; if (!(' + expr(ge.elt) +
                        ')) return false; } return true; }())')
            if name == 'tuple' and len(n.args) == 1 and isinstance(n.args[0], ast.GeneratorExp):
                ge = n.args[0]
                assert len(ge.generators) == 1
                comp = ge.generators[0]
                assert isinstance(comp.target, ast.Name)
                var = ident(comp.target.id)
                it = comp.iter
                assert isinstance(it, ast.Call) and isinstance(it.func, ast.Name) and it.func.id == 'range'
                if len(it.args) == 1:
                    count_node = it.args[0]
                    if isinstance(count_node, ast.Call) and isinstance(count_node.func, ast.Name) \
                            and count_node.func.id == 'len':
                        count = ident(count_node.args[0].id) + '.size()'
                    else:
                        count = expr(count_node)
                else:
                    raise ValueError('unsupported range: ' + ast.unparse(it))
                cond = ' && '.join('(' + expr(c) + ')' for c in comp.ifs) if comp.ifs else ''
                elt = expr(ge.elt)
                body = 'if (' + cond + ') _v.push_back(' + elt + ');' if cond else '_v.push_back(' + elt + ');'
                return ('([&]() { std::vector<uint64_t> _v; for (uint64_t ' + var + ' = 0; ' + var +
                        ' < ' + count + '; ++' + var + ') { ' + body + ' } return _v; }())')
            if name in functions:
                args = list(n.args)
                if functions[name].args.args and functions[name].args.args[0].arg == 'gen':
                    if args and isinstance(args[0], ast.Name) and args[0].id == 'gen':
                        args = args[1:]
                    out = [expr(x) for x in args]
                    return name + '(ctx' + (', ' + ', '.join(out) if out else '') + ')'
                out = [expr(x) for x in args]
                return name + '(' + ', '.join(out) + ')'
        raise ValueError(ast.dump(n))
    if isinstance(n, ast.JoinedStr):
        parts = []
        for item in n.values:
            if isinstance(item, ast.Constant):
                parts.append(string_expr(item.value))
            elif isinstance(item, ast.FormattedValue):
                value = expr(item.value)
                fmt = item.format_spec
                spec = ''.join(x.value for x in fmt.values) if isinstance(fmt, ast.JoinedStr) else \
                    (fmt.value if isinstance(fmt, ast.Constant) else '')
                if spec == '#x':
                    parts.append('hex(' + value + ')')
                elif spec == 'x':
                    parts.append('hex(' + value + ').substr(2)')
                elif not spec:
                    parts.append('to_text(' + value + ')')
                else:
                    raise ValueError('unsupported f-string spec: ' + repr(spec))
            else:
                raise ValueError(ast.dump(item))
        if not parts:
            return string_expr('')
        return '(' + ' +\n        '.join(parts) + ')'
    if isinstance(n, ast.BinOp):
        if isinstance(n.op, ast.Mod) and isinstance(n.left, ast.Constant) and isinstance(n.left.value, str):
            return format_percent(n.left.value, n.right)
        ops = {ast.Add: '+', ast.Sub: '-', ast.Mult: '*', ast.FloorDiv: '/', ast.BitAnd: '&', ast.BitOr: '|',
               ast.BitXor: '^', ast.LShift: '<<', ast.RShift: '>>'}
        if type(n.op) in ops:
            return '(' + expr(n.left) + ' ' + ops[type(n.op)] + ' ' + expr(n.right) + ')'
        raise ValueError(ast.dump(n))
    if isinstance(n, ast.UnaryOp) and isinstance(n.op, ast.USub):
        return '(-' + expr(n.operand) + ')'
    if isinstance(n, ast.Compare):
        if len(n.ops) == 1 and isinstance(n.ops[0], ast.In):
            if isinstance(n.comparators[0], ast.Tuple):
                return '(' + ' || '.join(expr(n.left) + ' == ' + expr(x) for x in n.comparators[0].elts) + ')'
            return '(ctx.sites.count(' + expr(n.left) + ') != 0)'
        if len(n.ops) == 1 and isinstance(n.ops[0], (ast.Is, ast.IsNot)) and \
                isinstance(n.comparators[0], ast.Constant) and n.comparators[0].value is None:
            test = expr(n.left) + '.has_value()'
            return '(!' + test + ')' if isinstance(n.ops[0], ast.Is) else test
        ops = {ast.Eq: '==', ast.NotEq: '!=', ast.Lt: '<', ast.LtE: '<=', ast.Gt: '>', ast.GtE: '>='}
        values = [n.left] + n.comparators

        def comparison_value(value):
            if isinstance(value, ast.BinOp) and isinstance(value.op, ast.Sub):
                return '(static_cast<int64_t>(' + expr(value.left) + ') - static_cast<int64_t>(' + \
                       expr(value.right) + '))'
            return expr(value)

        return '(' + ' && '.join(comparison_value(values[i]) + ' ' + ops[type(op)] + ' ' +
                                  comparison_value(values[i + 1]) for i, op in enumerate(n.ops)) + ')'
    if isinstance(n, ast.BoolOp):
        op = ' && ' if isinstance(n.op, ast.And) else ' || '
        return '(' + op.join(expr(x) for x in n.values) + ')'
    if isinstance(n, ast.IfExp):
        test = n.test
        if isinstance(test, ast.Compare) and len(test.ops) == 1 and isinstance(test.ops[0], ast.IsNot) \
                and isinstance(test.comparators[0], ast.Constant) and test.comparators[0].value is None:
            left = expr(test.left)
            return '(' + left + '.has_value() ? *' + left + ' : ' + expr(n.orelse) + ')'
        return '(' + expr(test) + ' ? ' + expr(n.body) + ' : ' + expr(n.orelse) + ')'
    if isinstance(n, ast.Tuple):
        if any(isinstance(x, ast.Constant) and x.value is None for x in n.elts):
            return 'std::vector<std::optional<uint64_t>>{' + ', '.join(expr(x) for x in n.elts) + '}'
        return 'std::vector<uint64_t>{' + ', '.join(expr(x) for x in n.elts) + '}'
    raise ValueError(ast.dump(n))


def is_string_expr(n):
    return node_kind(n) == 'std::string'


def statements(body, indent='    ', assigned=None):
    lines = []
    assigned = set() if assigned is None else assigned
    for n in body:
        if isinstance(n, ast.Assert):
            lines.append(indent + 'validate(' + expr(n.test) + ', a, word(ctx, a));')
        elif isinstance(n, ast.Assign):
            target = n.targets[0]
            if isinstance(target, ast.Tuple):
                if isinstance(n.value, ast.Name) and n.value.id == 'regs':
                    continue
                if isinstance(n.value, ast.Tuple):
                    for t, v in zip(target.elts, n.value.elts):
                        tid = ident(t.id)
                        prefix = '' if tid in assigned else 'auto '
                        lines.append(indent + prefix + tid + ' = ' + expr(v) + ';')
                        assigned.add(tid)
                elif isinstance(n.value, ast.IfExp) and isinstance(n.value.body, ast.Tuple) and \
                        isinstance(n.value.orelse, ast.Tuple):
                    test = expr(n.value.test)
                    for t, a, b in zip(target.elts, n.value.body.elts, n.value.orelse.elts):
                        tid = ident(t.id)
                        prefix = '' if tid in assigned else 'auto '
                        lines.append(indent + prefix + tid + ' = (' + test + ' ? ' + expr(a) + ' : ' +
                                     expr(b) + ');')
                        assigned.add(tid)
                else:
                    raise ValueError(ast.dump(n))
            else:
                tid = ident(target.id)
                prefix = '' if tid in assigned else 'auto '
                lines.append(indent + prefix + tid + ' = ' + expr(n.value) + ';')
                assigned.add(tid)
        elif isinstance(n, ast.If):
            if isinstance(n.test, ast.Attribute) and n.test.attr == 'sc' and \
                    isinstance(n.test.value, ast.Attribute) and n.test.value.attr == 'lifter' and \
                    isinstance(n.test.value.value, ast.Name) and n.test.value.value.id == 'gen':
                # The PS5 title's generator is the portable C SIMD path (gen.lifter.sc is truthy).
                lines.extend(statements(n.body, indent, assigned))
                continue
            def assign_names(x):
                if not isinstance(x, ast.Assign):
                    return []
                t = x.targets[0]
                if isinstance(t, ast.Name):
                    return [t.id]
                if isinstance(t, ast.Tuple):
                    return [e.id for e in t.elts if isinstance(e, ast.Name)]
                return []

            def assign_values(x):
                t = x.targets[0]
                out = {}
                if isinstance(t, ast.Name):
                    out[t.id] = [x.value]
                elif isinstance(t, ast.Tuple) and isinstance(x.value, ast.Tuple):
                    for te, ve in zip(t.elts, x.value.elts):
                        if isinstance(te, ast.Name):
                            out[te.id] = [ve]
                elif isinstance(t, ast.Tuple) and isinstance(x.value, ast.IfExp):
                    for te, branch in zip(t.elts, ((x.value.body, x.value.orelse) if False else ())):
                        pass
                return out

            body_names = {name for x in n.body for name in assign_names(x)}
            else_names = {name for x in n.orelse for name in assign_names(x)}
            common = body_names & else_names
            values = {}
            for branch in (n.body, n.orelse):
                for x in branch:
                    if isinstance(x, ast.Assign):
                        for name, vs in assign_values(x).items():
                            if name in common:
                                values.setdefault(name, []).extend(vs)
            for name in sorted(common - assigned):
                nd = ident(name)
                if all(is_string_expr(v) for v in values.get(name, [])):
                    lines.append(indent + 'std::string ' + nd + ';')
                else:
                    lines.append(indent + 'uint64_t ' + nd + ' = 0;')
            assigned |= common
            lines.append(indent + 'if (' + expr(n.test) + ') {')
            lines.extend(statements(n.body, indent + '    ', assigned.copy()))
            if n.orelse:
                lines.append(indent + '} else {')
                lines.extend(statements(n.orelse, indent + '    ', assigned.copy()))
            lines.append(indent + '}')
        elif isinstance(n, ast.For):
            if (isinstance(n.iter, ast.Call) and isinstance(n.iter.func, ast.Attribute) and
                    n.iter.func.attr == 'items' and isinstance(n.iter.func.value, ast.Name) and
                    isinstance(n.target, ast.Tuple) and len(n.target.elts) == 2 and
                    all(isinstance(e, ast.Name) for e in n.target.elts)):
                var = ident(n.iter.func.value.id)
                a, b = (ident(e.id) for e in n.target.elts)
                lines.append(indent + 'for (const auto &_entry : ' + var + ') {')
                lines.append(indent + '    auto ' + a + ' = _entry.first;')
                lines.append(indent + '    auto ' + b + ' = _entry.second;')
                inner = assigned | {n.target.elts[0].id, n.target.elts[1].id}
                lines.extend(statements(n.body, indent + '    ', inner))
                lines.append(indent + '}')
            else:
                raise ValueError(ast.dump(n))
        elif isinstance(n, ast.Return):
            lines.append(indent + 'return ' + expr(n.value) + ';')
        elif isinstance(n, ast.Expr) and isinstance(n.value, ast.Constant):
            continue
        elif isinstance(n, ast.Expr):
            lines.append(indent + '(void)(' + expr(n.value) + ');')
        elif isinstance(n, ast.Pass):
            continue
        else:
            raise ValueError(ast.dump(n))
    return lines


def generate():
    out = ['// Generated by generate_patches.py from ../patches.py; do not edit.',
           'namespace generated_patches {']
    for name, value in globals_.items():
        if isinstance(value, ast.Constant) and isinstance(value.value, (int, float)):
            out.append('static const uint64_t ' + ident(name) + ' = ' + expr(value) + ';')
        elif isinstance(value, ast.Dict):
            entries = []
            for k, v in zip(value.keys, value.values):
                if not (isinstance(k, ast.Constant) and isinstance(k.value, int) and
                        isinstance(v, ast.Tuple) and all(isinstance(e, ast.Constant) and isinstance(e.value, int)
                                                         for e in v.elts)):
                    raise ValueError('unsupported global dict: ' + ast.dump(value))
                entries.append('{' + ', '.join([expr(k), 'std::vector<uint64_t>{' + ', '.join(expr(e) for e in v.elts) + '}']) + '}')
            out.append('static const std::map<uint64_t, std::vector<uint64_t>> ' + ident(name) + ' = {\n    ' +
                       ',\n    '.join(entries) + '\n};')
        else:
            raise ValueError('unsupported global: ' + name)
    out.extend(['static uint64_t _sub_sp(uint64_t n)', '{',
                '    return ' + expr(functions['_sub_sp'].body[0].value) + ';', '}'])
    # Explicit factory functions from the original generator (the frustum helper takes a tuple argument).
    for outer, args in (('_frustum_load', 'uint64_t word_, uint64_t r0, uint64_t r1, const std::string &what'),
                        ('_cam_reverse', 'uint64_t axis'), ('_pc_map_focus', 'bool position'),
                        ('_grass_fade', 'uint64_t base, uint64_t off')):
        node = explicit_factories[outer]
        out.append('static std::string ' + outer + '(const PatchContext &ctx, uint64_t a,')
        out.append('                                 ' + args + ')')
        out.append('{')
        for line in statements(node.body):
            out.append(line)
        out.append('}')

    # Generic factories: outer parameters become C++ parameters of the flattened inner patch function.
    for name, inner in factories.items():
        node = functions[name]
        args = ['const PatchContext &ctx', 'uint64_t a']
        defaults = defaults_of(node)
        for p in node.args.args:
            args.append(param_decl(name, p.arg, defaults.get(p.arg)))
        out.append('static std::string ' + name + '(' + ', '.join(args) + ')')
        out.append('{')
        out.extend(statements(inner.body))
        out.append('}')

    # Regular patch/helper functions take gen, a, ...; gen becomes ctx.
    skip = set(MANUAL) | set(EXPLICIT_FACTORIES) | set(factories) | {'_sub_sp'}
    for name, node in functions.items():
        if name in skip:
            continue
        args = ['const PatchContext &ctx']
        defaults = defaults_of(node)
        for a in node.args.args:
            if a.arg == 'gen':
                continue
            args.append(param_decl(name, a.arg, defaults.get(a.arg)))
        out.append('static std::string ' + name + '(' + ', '.join(args) + ')')
        out.append('{')
        out.extend(statements(node.body))
        out.append('}')

    out.append('struct SharedPatch { const char *a, *b, *name; };')
    out.append('static const SharedPatch shared_patches[] = {')
    for names, func in shared:
        key = '__shared_' + '+'.join(names)
        out.append('    {' + quote(names[0]) + ', ' + quote(names[1]) + ', ' + quote(key) + '},')
    if not shared:
        out.append('    {nullptr, nullptr, nullptr},')
    out.append('};')

    out.append('static std::string apply(const PatchContext &ctx, const std::string &name, uint64_t a)')
    out.append('{')
    for key, val in zip(table.keys, table.values):
        name = key.value
        if isinstance(val, ast.Name):
            call = val.id + '(ctx, a)'
        elif isinstance(val, ast.Call):
            if val.func.id == '_frustum_load':
                word, regs, what = val.args
                values = [expr(word), *(expr(x) for x in regs.elts), expr(what)]
                call = '_frustum_load(ctx, a, ' + ', '.join(values) + ')'
            else:
                fn = val.func.id
                args = [expr(x) for x in val.args]
                call = fn + '(ctx, a' + (', ' + ', '.join(args) if args else '') + ')'
        else:
            raise ValueError(ast.dump(val))
        out.append('    if (name == ' + quote(name) + ')')
        out.append('        return ' + call + ';')
    for names, func in shared:
        key = '__shared_' + '+'.join(names)
        out.append('    if (name == ' + quote(key) + ')')
        out.append('        return ' + func + '(ctx, a);')
    out.append('    throw std::runtime_error("unknown patch: " + name);')
    out.append('}')
    out.append('static const char *const names[] = {')
    out.extend('    ' + quote(k.value) + ',' for k in table.keys)
    out.extend(['};', '}'])
    return '\n'.join(out) + '\n'


if __name__ == '__main__':
    text = generate()
    if len(sys.argv) == 2 and sys.argv[1] == '--check':
        if (pathlib.Path(__file__).with_name('patches_generated.h')).read_text() != text:
            sys.exit('patches_generated.h diverges from patches.py; run generate_patches.py')
    else:
        pathlib.Path(__file__).with_name('patches_generated.h').write_text(text)
