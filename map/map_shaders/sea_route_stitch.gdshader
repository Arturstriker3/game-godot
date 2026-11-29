shader_type spatial;

// PESPONTO das rotas marítimas (M4) em ESPAÇO DE TELA.
//
// O traço e o vão têm tamanho fixo em PIXELS, como a costura de um tabuleiro —
// não crescem nem encolhem com o zoom. O padrão é calculado no fragmento a
// partir de uma coordenada de arco acumulada em pixels: cada instância do
// MultiMesh carrega `INSTANCE_CUSTOM = (px inicial do segmento, px do segmento)`
// e o vértice leva o X do quad (0..1 no comprimento) para essa coordenada. Como
// a fase é acumulada ao longo da polilinha, o espaçamento não reinicia nas
// junções dos 24 segmentos do arco.
//
// Sem cabeça de seta e sem animação: o pesponto é estático; o movimento do mar
// vem dos comboios 3D. A cor vem do uniforme (mesmo espaço autorado do shader
// do mar) e o alfa é o fade por zoom do `TradeFlowLayer`.

render_mode unshaded, cull_disabled, depth_test_disabled, depth_draw_never;

// `encode(1,64 · decode(v))` no pipeline deste projeto: na tela sai ~#22606A,
// um tom acima do feltro do mar (~#17505A).
uniform vec3 ink : source_color = vec3(0.098, 0.296, 0.328);
uniform float dash_px = 3.0;
uniform float gap_px = 5.0;
uniform float alpha : hint_range(0.0, 1.0) = 0.92;

varying float v_px;
varying float v_side;

void vertex() {
	v_px = INSTANCE_CUSTOM.x + (VERTEX.x + 0.5) * INSTANCE_CUSTOM.y;
	v_side = VERTEX.y;
}

void fragment() {
	float period = max(dash_px + gap_px, 1.0);
	float phase = fract(v_px / period) * period;
	// Um pixel de anti-aliasing nas pontas do traço (fwidth dá o avanço do
	// padrão no pixel).
	float aa = max(fwidth(v_px), 0.5);
	float on = smoothstep(0.0, aa, phase)
		* (1.0 - smoothstep(dash_px - aa, dash_px, phase));
	// Borda suave na largura: o traço tem ~1 px e não pode ler como serrilhado.
	float edge = 1.0 - smoothstep(0.32, 0.5, abs(v_side));
	ALBEDO = ink;
	ALPHA = clamp(on * edge * alpha, 0.0, 1.0);
}
