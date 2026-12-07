export type Color = [number, number, number, number];
export type Line = { x1: number; y1: number; x2: number; y2: number; color: Color; width: number };
export interface SurfaceBackend {
  render(width: number, height: number, background: Color, lines: Line[]): void;
  dispose(): void;
}

export class Canvas2DBackend implements SurfaceBackend {
  constructor(private readonly context: CanvasRenderingContext2D) {}
  render(width: number, height: number, background: Color, lines: Line[]): void {
    const c = this.context;
    const rgba = ([r, g, b, a]: Color) => `rgba(${Math.round(r * 255)}, ${Math.round(g * 255)}, ${Math.round(b * 255)}, ${a})`;
    c.save();
    c.setTransform(1, 0, 0, 1, 0, 0);
    c.lineCap = 'butt';
    c.clearRect(0, 0, width, height);
    c.fillStyle = rgba(background);
    c.fillRect(0, 0, width, height);
    for (const line of lines) {
      c.strokeStyle = rgba(line.color);
      c.lineWidth = line.width;
      c.beginPath();
      c.moveTo(line.x1, line.y1);
      c.lineTo(line.x2, line.y2);
      c.stroke();
    }
    c.restore();
  }
  dispose(): void {}
}

function shader(gl: WebGL2RenderingContext, kind: number, source: string): WebGLShader {
  const result = gl.createShader(kind);
  if (!result) throw new Error('Unable to create WebGL shader');
  gl.shaderSource(result, source);
  gl.compileShader(result);
  if (!gl.getShaderParameter(result, gl.COMPILE_STATUS)) {
    const message = gl.getShaderInfoLog(result);
    gl.deleteShader(result);
    throw new Error(`WebGL shader compilation failed: ${message}`);
  }
  return result;
}

export class WebGL2Backend implements SurfaceBackend {
  private readonly program: WebGLProgram;
  private readonly buffer: WebGLBuffer;
  private readonly vao: WebGLVertexArrayObject;
  private readonly resolution: WebGLUniformLocation;
  constructor(private readonly gl: WebGL2RenderingContext) {
    const vertex = shader(gl, gl.VERTEX_SHADER, `#version 300 es
in vec2 position; in vec4 color; uniform vec2 resolution; out vec4 vColor;
void main() { vec2 p = position / resolution * 2.0 - 1.0; gl_Position = vec4(p.x, -p.y, 0, 1); vColor = color; }`);
    const fragment = shader(gl, gl.FRAGMENT_SHADER, `#version 300 es
precision mediump float; in vec4 vColor; out vec4 outColor;
void main() { outColor = vColor; }`);
    const program = gl.createProgram();
    if (!program) throw new Error('Unable to create WebGL program');
    gl.attachShader(program, vertex); gl.attachShader(program, fragment); gl.linkProgram(program);
    gl.deleteShader(vertex); gl.deleteShader(fragment);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(`WebGL program link failed: ${gl.getProgramInfoLog(program)}`);
    const buffer = gl.createBuffer(); const vao = gl.createVertexArray();
    const resolution = gl.getUniformLocation(program, 'resolution');
    if (!buffer || !vao || !resolution) throw new Error('Unable to initialize WebGL resources');
    this.program = program; this.buffer = buffer; this.vao = vao; this.resolution = resolution;
    gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
    const position = gl.getAttribLocation(program, 'position'); const color = gl.getAttribLocation(program, 'color');
    gl.enableVertexAttribArray(position); gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 24, 0);
    gl.enableVertexAttribArray(color); gl.vertexAttribPointer(color, 4, gl.FLOAT, false, 24, 8);
    gl.bindVertexArray(null);
  }
  render(width: number, height: number, background: Color, lines: Line[]): void {
    const gl = this.gl;
    gl.viewport(0, 0, width, height); gl.clearColor(...background); gl.clear(gl.COLOR_BUFFER_BIT);
    const vertices: number[] = [];
    for (const line of lines) {
      const dx = line.x2 - line.x1, dy = line.y2 - line.y1;
      const length = Math.hypot(dx, dy);
      if (!length) continue;
      const nx = -dy / length * line.width / 2, ny = dx / length * line.width / 2;
      const a = [line.x1 + nx, line.y1 + ny], b = [line.x1 - nx, line.y1 - ny];
      const c = [line.x2 + nx, line.y2 + ny], d = [line.x2 - nx, line.y2 - ny];
      for (const p of [a, b, c, c, b, d]) vertices.push(p[0], p[1], ...line.color);
    }
    gl.useProgram(this.program); gl.bindVertexArray(this.vao); gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(vertices), gl.DYNAMIC_DRAW);
    gl.uniform2f(this.resolution, width, height);
    gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
    gl.drawArrays(gl.TRIANGLES, 0, vertices.length / 6); gl.bindVertexArray(null);
  }
  dispose(): void { this.gl.deleteBuffer(this.buffer); this.gl.deleteVertexArray(this.vao); this.gl.deleteProgram(this.program); }
}
