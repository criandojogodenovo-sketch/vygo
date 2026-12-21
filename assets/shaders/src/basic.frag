#version 450
// VYGO — fragment: lambert direcional + ambiente + rim suave

layout(location = 0) in vec3 fragColor;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec3 fragWorldPos;

layout(location = 0) out vec4 outColor;

void main()
{
    // luz vinda da câmara (key light fixa em espaço mundo, levemente elevada)
    vec3 lightDir = normalize(vec3(0.4, 0.8, 0.45));
    vec3 normal   = normalize(fragNormal);

    float lambert = max(dot(normal, lightDir), 0.0);
    float ambient = 0.22;

    // rim light para silhueta ler melhor no fundo escuro do editor
    vec3 viewDir = normalize(-fragWorldPos); // aproximação: câmara na origem do espaço da câmara
    float rim = pow(1.0 - max(dot(normal, viewDir), 0.0), 3.0) * 0.25;

    vec3 color = fragColor * (ambient + lambert * 0.85) + fragColor * rim;
    outColor = vec4(color, 1.0);
}
