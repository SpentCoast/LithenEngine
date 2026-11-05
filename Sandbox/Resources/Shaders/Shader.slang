struct VSInput
{
    float3 inPosition;
    float3 inColor;
    float3 inNormal;
    float2 inTexCoord;
};

struct UniformBuffer
{
    float4x4 model;
    float4x4 view;
    float4x4 projection;
    float4 lightPos;
    float4 lightColor;
    float4 viewPos;
};
ConstantBuffer<UniformBuffer> ubo;

struct VSOutput
{
    float4 position : SV_Position;
    float3 fragColor;
    float2 fragTexCoord;
    float3 fragPos;
    float3 fragNormal;
};

[shader("vertex")]
VSOutput vertMain(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(ubo.model, float4(input.inPosition, 1.0));
    output.position = mul(ubo.projection, mul(ubo.view, worldPos));

    output.fragPos = worldPos.xyz;
    output.fragNormal = mul((float3x3)ubo.model, input.inNormal);
    output.fragColor = input.inColor;
    output.fragTexCoord = input.inTexCoord;

    return output;
}

Sampler2D texture;

[shader("fragment")]
float4 fragMain(VSOutput input) : SV_Target
{
    float3 norm = normalize(input.fragNormal);
    float3 lightDir = normalize(ubo.lightPos.xyz - input.fragPos);

    // 1. Ambient Lighting (Base illumination)
    float ambientStrength = ubo.lightColor.w;
    float3 ambient = ambientStrength * ubo.lightColor.xyz;

    // 2. Diffuse Lighting (Directional illumination)
    float diff = max(dot(norm, lightDir), 0.0);

    // 3. Specular Lighting (Shiny highlights - Blinn Phong)
    float3 viewDir = normalize(ubo.viewPos.xyz - input.fragPos);
    float3 halfwayDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(norm, halfwayDir), 0.0), 32.0); // 32 = Shininess

    // Calculate light attenuation (falloff over distance)
    float distance = length(ubo.lightPos.xyz - input.fragPos);
    float attenuation = 1.0 / (distance * distance);

    // Combine everything
    float intensity = ubo.lightPos.w;
    float3 diffuse = diff * ubo.lightColor.xyz * intensity * attenuation;
    float3 specular = spec * ubo.lightColor.xyz * intensity * attenuation;

    float4 texColor = texture.Sample(input.fragTexCoord);
    float3 finalColor = (ambient + diffuse + specular) * texColor.xyz * input.fragColor;

    return float4(finalColor, texColor.a);
}
