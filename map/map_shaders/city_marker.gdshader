// Marcador de cidade do tabuleiro (M3): disco de latão fosco com anel fino de
// esmalte colorido. A capital usa hexágono de latão com borda dupla.
//
// Desenhado por um único quad billboard (procedural no fragmento): nítido em
// todos os zooms, sem mesh 3D nem textura. Dois usos:
//   - MultiMesh (cidades fora do LOD detalhado): a cor do esmalte vem por
//     instância em `COLOR` e a forma em `INSTANCE_CUSTOM.x` (0 disco, 1 hex).
//   - MeshInstance3D (cidades detalhadas): cor/forma por uniforme do material.
//
// O miolo escuro é onde o glifo da cidade (Sprite3D marfim) é desenhado por
// cima, na prioridade de render seguinte. O anel de esmalte é o status de
// suprimento que o HUD já publica (verde ok / âmbar aperto / vermelho crise).

shader_type spatial;
render_mode unshaded, cull_disabled, depth_test_disabled, blend_mix;

uniform vec3 brass_light : source_color = vec3(0.760, 0.615, 0.345);
uniform vec3 brass_mid : source_color = vec3(0.565, 0.435, 0.225);
uniform vec3 brass_dark : source_color = vec3(0.315, 0.235, 0.120);
uniform vec3 inset_color : source_color = vec3(0.085, 0.095, 0.088);
uniform vec3 gap_color : source_color = vec3(0.045, 0.050, 0.048);
// Cor do esmalte; no MultiMesh fica branca e `COLOR` traz a cor por instância.
uniform vec4 enamel_color : source_color = vec4(1.0);
uniform float shape : hint_range(0.0, 1.0) = 0.0;
uniform float alpha = 1.0;
uniform bool use_instance_color = false;
uniform float grain_strength : hint_range(0.0, 1.0) = 0.55;

varying vec2 marker_uv;
varying vec4 marker_tint;
varying float marker_shape;

float marker_hash(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

// Raio do hexágono na direção do ponto (q=1 na borda, qualquer ângulo):
// face plana a 0,866·r e ponta a r. Assim as bandas do marcador são hexágonos
// concêntricos, como o disco tem círculos concêntricos.
float marker_hex_radius(vec2 p, float r) {
	float a = atan(p.y, p.x);
	float sector = abs(mod(a + 0.5235987756, 1.0471975512) - 0.5235987756);
	return r * 0.8660254 / max(cos(sector), 0.001);
}

void vertex() {
	// Billboard: a base do quad acompanha a câmera, preservando a escala da
	// instância (MODEL_MATRIX já inclui o transform do MultiMesh/mesh).
	mat4 billboard = mat4(
		vec4(INV_VIEW_MATRIX[0].xyz * length(MODEL_MATRIX[0].xyz), 0.0),
		vec4(INV_VIEW_MATRIX[1].xyz * length(MODEL_MATRIX[1].xyz), 0.0),
		vec4(INV_VIEW_MATRIX[2].xyz * length(MODEL_MATRIX[2].xyz), 0.0),
		MODEL_MATRIX[3]);
	MODELVIEW_MATRIX = VIEW_MATRIX * billboard;
	marker_uv = UV;
	marker_tint = use_instance_color ? COLOR : enamel_color;
	marker_shape = max(shape, step(0.5, INSTANCE_CUSTOM.x));
}

void fragment() {
	vec2 p = marker_uv * 2.0 - 1.0;
	// Coordenada radial normalizada: 0 no centro, 1 na borda (círculo ou hex).
	float radius = mix(0.975, marker_hex_radius(p, 0.975), marker_shape);
	float q = length(p) / max(radius, 0.001);
	float aa = max(fwidth(q) * 1.2, 0.002);

	float body = 1.0 - smoothstep(1.0 - aa, 1.0 + aa, q);
	// Bandas: esmalte fino na borda, sulco escuro, latão e miolo do glifo.
	float enamel_band = smoothstep(0.880 - aa, 0.880 + aa, q);
	float gap_band = smoothstep(0.835 - aa, 0.835 + aa, q)
			* (1.0 - smoothstep(0.880 - aa, 0.880 + aa, q));
	float brass_band = smoothstep(0.560 - aa, 0.560 + aa, q)
			* (1.0 - smoothstep(0.835 - aa, 0.835 + aa, q));

	// Latão fosco: gradiente fixo de luz (não depende da câmera) + grão de
	// metal que some quando o marcador fica pequeno na tela.
	float metal = clamp(0.5 + 0.40 * dot(normalize(vec2(-0.55, 0.84)), p),
			0.0, 1.0);
	vec3 brass = mix(brass_dark, brass_mid, smoothstep(0.08, 0.72, metal));
	brass = mix(brass, brass_light, 0.55 * smoothstep(0.52, 0.96, metal)
			* (0.55 + 0.45 * clamp(q, 0.0, 1.0)));
	float grain_fade = 1.0 - smoothstep(0.06, 0.20, aa);
	float grain = marker_hash(floor((p * 0.5 + 0.5) * 320.0));
	brass *= 0.945 + (grain - 0.5) * grain_strength * 0.14 * grain_fade;

	// Miolo escuro com vinheta suave (o glifo marfim entra por cima).
	vec3 inset = inset_color
			* (0.90 + 0.18 * (1.0 - clamp(q / 0.56, 0.0, 1.0)));

	vec4 tint = marker_tint;
	vec3 enamel = tint.rgb * (0.92 + 0.10 * (1.0 - smoothstep(0.88, 1.0, q)));

	vec3 color = inset;
	color = mix(color, brass, clamp(brass_band, 0.0, 1.0));
	color = mix(color, gap_color, clamp(gap_band, 0.0, 1.0));
	color = mix(color, enamel, clamp(enamel_band, 0.0, 1.0));
	// Borda dupla da capital: segundo aro fino de latão dentro do miolo.
	float double_border = marker_shape
			* smoothstep(0.600 - aa, 0.600 + aa, q)
			* (1.0 - smoothstep(0.635 - aa, 0.635 + aa, q));
	color = mix(color, brass_light * 1.02, clamp(double_border, 0.0, 1.0));

	ALBEDO = color;
	ALPHA = body * alpha * tint.a;
}
