// Generate the GitBook source in docs/gitbook from the Lua API catalogue.
//
//   node port/web/make-gitbook-docs.js <repo>/docs/gitbook
//
// The catalogue is the same file the in-browser LUA API DOCS page uses. Keep it as the single source of truth:
// update port/web/www/lua-api.js, then run this script and commit the generated Markdown.
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const here = __dirname;
const outDir = path.resolve(process.argv[2] || path.join(here, '..', '..', 'docs', 'gitbook'));

const code = fs.readFileSync(path.join(here, 'www', 'lua-api.js'), 'utf8');
const context = { window: {} };
vm.createContext(context);
vm.runInContext(code, context);
const groups = context.window.LUA_API || [];

function slug(text)
{
    return String(text).toLowerCase().replace(/&/g, ' and ').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
}

function pageFor(group)
{
    const lines = [];
    lines.push('# ' + group.c);
    lines.push('');
    lines.push('| Function | Signature | Returns |');
    lines.push('| --- | --- | --- |');
    for (const row of group.f) {
        lines.push('| [`' + row[0] + '`](#' + slug(row[0]) + ') | `' + row[1] + '` | ' + (row[2] || '') + ' |');
    }
    lines.push('');
    for (const row of group.f) {
        lines.push('## `' + row[0] + '`');
        lines.push('');
        lines.push('```lua');
        lines.push(row[1]);
        lines.push('```');
        if (row[2])
            lines.push('**Returns:** ' + row[2] + (row[5] ? ' · **PORT extension**' : ''));
        else if (row[5])
            lines.push('**PORT extension**');
        lines.push('');
        if (row[3])
            lines.push(row[3]);
        if (row[4]) {
            lines.push('');
            lines.push('```lua');
            lines.push(row[4]);
            lines.push('```');
        }
        lines.push('');
    }
    return lines.join('\n') + '\n';
}

fs.mkdirSync(outDir, { recursive: true });

const readme = [
    '# WebAndreas Lua API',
    '',
    'The wasm port embeds a MoonLoader-compatible Lua 5.1 runtime. This GitBook is generated from the same catalogue as',
    'the in-game **LUA API DOCS** page, so every function registered in the build is listed with its signature and an example.',
    '',
    'Port extensions are marked **PORT**. Everything else uses the MoonLoader name; behaviour may be a subset of desktop',
    'MoonLoader (no FFI, LuaJIT bytecode, SAMPFUNCS/SA-MP, D3D9 or native plugins).',
    '',
    '## Getting started',
    '',
    'A script is a `.lua` file in `moonloader/` with a `main` function:',
    '',
    '```lua',
    'script_name("Hello")',
    'function main()',
    '    print("loaded")',
    '    while true do',
    '        if wasKeyPressed(0x76) then',
    '            print("F7")',
    '        end',
    '        wait(0)',
    '    end',
    'end',
    '```',
    '',
    'Use `wait(ms)` inside every loop. Entity handles are the values returned by `getPlayerChar`,',
    '`createCar`, `getAllPeds` and the other entity functions.',
    '',
    '## Opcode bridge',
    '',
    '`runOpcode(opcode, args, resultTypes)` calls an SCM command through the game VM. The caller provides the types',
    'because the VM has no signature table. Each argument is `{"type", value}`:',
    '',
    '| Type | Meaning |',
    '| --- | --- |',
    '| `i` | 32-bit integer |',
    '| `f` | 32-bit float |',
    '| `b` | boolean (integer) |',
    '| `ped` / `car` / `obj` | Moon entity handle, translated to a script handle |',
    '| `g` / `l` | script global/local variable index |',
    '',
    'Result letters are `i`, `f`, `b` (compare flag), `ped`, `car`, `obj`. Results keep the opcode’s native units:',
    'GET_CHAR_HEADING (`0x0172`) is degrees with `"f"`; GET_CHAR_HEALTH (`0x0226`) is an int with `"i"`.',
    '',
    '```lua',
    '-- GET_CHAR_COORDINATES',
    'local x, y, z = runOpcode(0x00A0, {{"ped", playerPed}}, "fff")',
    '',
    '-- SET_CHAR_COORDINATES',
    'runOpcode(0x00A1, {{"ped", playerPed}, {"f", x}, {"f", y}, {"f", z + 1}})',
    '```',
    '',
    'Not every command is safe outside a real script. Use ordinary getters, setters and actions; avoid GOTO, GOSUB,',
    'WAIT and mission-control commands.',
    '',
    '## Full reference',
    '',
    'Use the pages in the table of contents. The catalogue is generated from `port/web/www/lua-api.js`; run',
    '`node port/web/make-gitbook-docs.js docs/gitbook` after editing it.',
    '',
].join('\n');
fs.writeFileSync(path.join(outDir, 'README.md'), readme);

const summary = ['# Summary', '', '* [Introduction](README.md)'];
for (const group of groups) {
    const file = slug(group.c) + '.md';
    fs.writeFileSync(path.join(outDir, file), pageFor(group));
    summary.push('* [' + group.c + '](' + file + ')');
}
summary.push('');
fs.writeFileSync(path.join(outDir, 'SUMMARY.md'), summary.join('\n'));

console.log('gitbook: wrote ' + (groups.length + 2) + ' files to ' + outDir);
