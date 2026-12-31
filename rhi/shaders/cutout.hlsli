// Texture cut-outs in the traced scene (leaves, fences, grates): a triangle of an instance flagged as not opaque stops a
// ray only where its texture's alpha passes the object's alpha test.
//   atlas     one small copy (128 x 128) of each cut-out texture, drawn by Direct3D 11 from the game's own texture
//   instInfo  per instance of the top-level structure: where its mesh's texture coordinates start in triUv, its tile, its alpha threshold
//   triUv     per triangle three texture coordinates, each two halves in one uint
// The shaders that include this trace with instance mask 0xe3: everything but bit 2 (0x04), which marks glass, and bit 4 (0x10), the player's own body in first person (it casts only in the rhi\rt passes, which know a first-person pixel) (F4RHI_RTGLASS;
// only the rhi\rt shadow rays meet it, and glass has no record here). Every other instance carries 0xff, as it always has.
Texture2D<float4> atlas : register(t2);
struct InstInfo { uint uvBase; uint tile; float alphaRef; uint corners; };   // corners: 1 the vertices' alpha counts too, three bytes a triangle in front of the coordinates (triangle t at triUv[uvBase - 1 - t])
StructuredBuffer<InstInfo> instInfo : register(t3);
StructuredBuffer<uint> triUv : register(t4);

float2 HalfUv(uint v) { return float2(f16tof32(v & 0xffff), f16tof32(v >> 16)); }
bool CutoutSolid(uint inst, uint prim, float2 bary)
{
    InstInfo i = instInfo[inst];
    float2 a = HalfUv(triUv[i.uvBase + prim * 3]), b = HalfUv(triUv[i.uvBase + prim * 3 + 1]), c = HalfUv(triUv[i.uvBase + prim * 3 + 2]);
    float2 uv = frac(a + (b - a) * bary.x + (c - a) * bary.y);
    int2 at = int2(i.tile & 0xffff, i.tile >> 16) + min(int2(uv * 128), 127);
    float alpha = atlas.Load(int3(at, 0)).a;
    if (i.corners) { uint w = triUv[i.uvBase - 1 - prim]; alpha *= dot(float3(w & 255, (w >> 8) & 255, (w >> 16) & 255), float3(1 - bary.x - bary.y, bary.x, bary.y)) * (1.0 / 255.0); }
    return alpha >= i.alphaRef;
}
// Runs a ray query to its end, testing cut-out triangles on the way.
#define TRACE(q) while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && CutoutSolid(q.CandidateInstanceIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) q.CommitNonOpaqueTriangleHit(); }
