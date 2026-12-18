uniform bool hasScatterDepth=false;
uniform sampler2D scatterBackDepth;
uniform mat4 scatterInverseVP;
uniform vec2 scatterViewport;
uniform float scatterExtent=1.0;
uniform float volumeScatter=0.0,scatterAnisotropy=0.0;
uniform vec3 multiscatterColor=vec3(0);
