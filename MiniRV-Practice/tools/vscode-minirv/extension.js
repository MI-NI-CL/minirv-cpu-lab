// Tiny assembler for the UART exercise. Execution uses the Verilated model.
const fs = require('fs')
const path = require('path')

function assemble(source) {
  const words = []
  const reg = 'x([0-9]|1[0-5])'
  for (const [i, raw] of source.split(/\r?\n/).entries()) {
    const line = raw.replace(/'.'|#.*/g, token => token.startsWith('#') ? '' : token).trim()
    if (!line) continue
    const match = (pattern) => new RegExp('^' + pattern.replace(/R/g, reg)
      .replace(/ /g, '\\s+').replace(/,/g, '\\s*,\\s*') + '$', 'i').exec(line)
    let m, word
    if ((m = match("addi R,R,('[\\x20-\\x7e]'|-?(?:0x[0-9a-f]+|[0-9]+))"))) {
      const imm = m[3][0] === "'" ? m[3].charCodeAt(1) :
        (m[3].startsWith('-') ? -Number(m[3].slice(1)) : Number(m[3]))
      if (!Number.isInteger(imm) || imm < -2048 || imm > 2047) throw Error('ADDI 立即数超出范围')
      word = (imm << 20) | (m[2] << 15) | (m[1] << 7) | 0x13
    } else if ((m = match('lui R,(0x[0-9a-f]+|[0-9]+)'))) {
      if (+m[2] > 1048575) throw Error('LUI 只填高 20 位，如 0x10000')
      word = (m[2] << 12) | (m[1] << 7) | 0x37
    } else if ((m = match('sb R,(-?[0-9]+)\\(R\\)'))) {
      const off = +m[2]
      if (off < -2048 || off > 2047) throw Error('SB 偏移量超出范围')
      word = ((off & 0xfe0) << 20) | (m[1] << 20) | (m[3] << 15) | ((off & 31) << 7) | 0x23
    } else {
      throw Error('请检查第 ' + (i + 1) + ' 行。串口练习支持 addi、lui 和 sb。')
    }
    words.push(word >>> 0)
  }
  if (!words.length || words.length > 500) throw Error('请输入 1 至 500 行汇编指令。')
  words.push(0x513, 0x100073) // addi x10, x0, 0 and ebreak
  const buf = Buffer.alloc(words.length * 4)
  words.forEach((x, i) => buf.writeUInt32LE(x, i * 4))
  return buf
}

exports.assemble = assemble
exports.activate = function (ctx) {
  const v = require('vscode')
  const ch = v.window.createOutputChannel('MiniRV 串口')
  const btn = v.window.createStatusBarItem(v.StatusBarAlignment.Left, 10000)
  btn.command = 'minirvPractice.runUart'
  btn.text = '$(play) 运行 MiniRV'

  // Keep output inside the course exercise directory, independent of checkout path.
  function exerciseRoot(doc) {
    if (!v.workspace.isTrusted || doc?.uri.scheme !== 'file' || !v.workspace.getWorkspaceFolder(doc.uri)) return
    if (!/\.s$/i.test(doc.fileName)) return
    const root = path.dirname(doc.uri.fsPath)
    if (path.basename(root).toLowerCase() === 'vscode' &&
        path.basename(path.dirname(root)).toLowerCase() === 'minirv-practice') return root
  }

  const ready = () => exerciseRoot(v.window.activeTextEditor?.document) ? btn.show() : btn.hide()
  ctx.subscriptions.push(ch, btn, v.window.onDidChangeActiveTextEditor(ready),
    v.commands.registerCommand(btn.command, async () => {
      try {
        const doc = v.window.activeTextEditor?.document
        const root = exerciseRoot(doc)
        if (!root) return
        const buf = assemble(doc.getText())
        const modulePath = path.join(__dirname, 'minirv.node')
        if (!fs.existsSync(modulePath)) throw Error('请先构建 minirv.node，步骤见 MiniRV-Practice/README.md。')
        if (doc.isDirty && !await doc.save()) throw Error('请先保存文件')
        const out = path.join(root, 'out')
        fs.mkdirSync(out, {recursive: true})
        fs.writeFileSync(path.join(out, 'program.bin'), buf)
        const code = require(modulePath)(out)
        const stats = JSON.parse(fs.readFileSync(path.join(out, 'stats.json'), 'utf8'))
        const bytes = fs.readFileSync(path.join(out, 'uart.serial'))
        ch.clear()
        ch.appendLine('串口输出  →  ' + (bytes.length ? bytes.toString('ascii') : '（未收到字节）'))
        ch.appendLine('收到 ' + bytes.length + ' 字节    ' +
          Array.from(bytes, x => '0x' + x.toString(16).toUpperCase().padStart(2, '0')).join(' '))
        ch.appendLine('MiniRV   /   Verilator RTL   /   ' + stats.reason + '   /   ' + stats.cycles + ' 周期')
        if (code) ch.appendLine('运行未正常结束，请检查地址。')
      } catch (e) {
        ch.clear()
        ch.appendLine(e.message)
      }
      ch.show(true)
    }))
  ready()
}
