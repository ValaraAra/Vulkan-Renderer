#version 460

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

struct DebugBox
{
	vec3 center;
	uint color;
	vec3 extent;
	uint padding;
};

layout(buffer_reference, scalar) readonly buffer DebugBoxPtr
{
	DebugBox boxes[];
};

layout(push_constant, scalar) uniform DebugConstants
{
	mat4 viewProjection;
	mat4 frustumTransform;
	uint64_t boxesAddress;
	uint maxBoxes;
	uint frustumColor;
} debugConstants;

layout(location = 0) out vec4 outColor;

// Corner pairs for the 12 edges (x, y, z) of cube [-1, 1]
const uint EdgeCorners[24] = uint[](
	0, 1, 2, 3, 4, 5, 6, 7,
	0, 2, 1, 3, 4, 6, 5, 7,
	0, 4, 1, 5, 2, 6, 3, 7
);

void main()
{
	uint corner = EdgeCorners[gl_VertexIndex];
	vec3 cube = vec3((corner & 1u) != 0u ? 1.0 : -1.0, (corner & 2u) != 0u ? 1.0 : -1.0, (corner & 4u) != 0u ? 1.0 : -1.0);

	// Frustum
	if (debugConstants.boxesAddress == 0)
	{
		vec4 world = debugConstants.frustumTransform * vec4(cube, 1.0);

		gl_Position = debugConstants.viewProjection * vec4(world.xyz / world.w, 1.0);
		gl_Position.z = min(gl_Position.z, gl_Position.w); // Clamp depth to the far plane to prevent clipping
		outColor = unpackUnorm4x8(debugConstants.frustumColor);

		return;
	}

	// Discard if the cap is exceeded
	if (gl_InstanceIndex >= debugConstants.maxBoxes)
	{
		gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
		outColor = vec4(0.0);

		return;
	}

	DebugBox box = DebugBoxPtr(debugConstants.boxesAddress).boxes[gl_InstanceIndex];

	gl_Position = debugConstants.viewProjection * vec4(box.center + cube * box.extent, 1.0);
	outColor = unpackUnorm4x8(box.color);
}
