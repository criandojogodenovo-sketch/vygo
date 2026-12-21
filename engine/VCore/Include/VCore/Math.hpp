// VYGO Engine — VCore/Math.hpp
// Matemática essencial para transformações: Vec2/Vec3/Vec4, Quat, Mat4.
// Implementação própria, minimalista e testável (sem dependências externas).

#pragma once

#include "VCore/Fundamental.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vygo::vc::math
{

inline constexpr f32 kPi     = 3.14159265358979323846f;
inline constexpr f32 kEpsilon = 1e-6f;

[[nodiscard]] constexpr f32 Radians(f32 deg) { return deg * (kPi / 180.0f); }
[[nodiscard]] constexpr f32 Degrees(f32 rad) { return rad * (180.0f / kPi); }

// ------------------------------------------------------------------- Vec2

struct Vec2
{
    f32 x = 0.0f, y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(f32 x_, f32 y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(f32 s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(f32 s) const { return {x / s, y / s}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }

    [[nodiscard]] constexpr bool operator==(const Vec2& o) const
    {
        return x == o.x && y == o.y;
    }
};

// ------------------------------------------------------------------- Vec3

struct Vec3
{
    f32 x = 0.0f, y = 0.0f, z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(f32 s) : x(s), y(s), z(s) {}
    constexpr Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}

    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; } // Hadamard
    constexpr Vec3 operator/(f32 s) const { return {x / s, y / s, z / s}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(f32 s) { x *= s; y *= s; z *= s; return *this; }

    [[nodiscard]] constexpr bool operator==(const Vec3& o) const
    {
        return x == o.x && y == o.y && z == o.z;
    }

    [[nodiscard]] static constexpr Vec3 Zero()  { return {0, 0, 0}; }
    [[nodiscard]] static constexpr Vec3 One()   { return {1, 1, 1}; }
    [[nodiscard]] static constexpr Vec3 Right() { return {1, 0, 0}; }
    [[nodiscard]] static constexpr Vec3 Up()    { return {0, 1, 0}; }
    [[nodiscard]] static constexpr Vec3 Forward() { return {0, 0, -1}; } // convenção -Z (Vulkan + Y-up)

    [[nodiscard]] f32 Length()   const { return std::sqrt(x * x + y * y + z * z); }
    [[nodiscard]] f32 LengthSq() const { return x * x + y * y + z * z; }

    [[nodiscard]] Vec3 Normalized() const
    {
        const f32 len = Length();
        return (len > kEpsilon) ? Vec3{x / len, y / len, z / len} : Vec3{};
    }

    [[nodiscard]] static f32 Dot(const Vec3& a, const Vec3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    [[nodiscard]] static Vec3 Cross(const Vec3& a, const Vec3& b)
    {
        return {a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x};
    }
    /// Interpolação linear.
    [[nodiscard]] static Vec3 Lerp(const Vec3& a, const Vec3& b, f32 t)
    {
        return a + (b - a) * t;
    }
};

using Point3 = Vec3;

// ------------------------------------------------------------------- Vec4

struct Vec4
{
    f32 x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    constexpr Vec4() = default;
    constexpr Vec4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, f32 w_) : x(v.x), y(v.y), z(v.z), w(w_) {}

    constexpr Vec4 operator+(const Vec4& o) const { return {x+o.x, y+o.y, z+o.z, w+o.w}; }
    constexpr Vec4 operator*(f32 s) const { return {x*s, y*s, z*s, w*s}; }
    [[nodiscard]] constexpr bool operator==(const Vec4& o) const
    {
        return x == o.x && y == o.y && z == o.z && w == o.w;
    }
};

// ------------------------------------------------------------------- Quat

/// Quaternion (x, y, z, w) — rotações sem gimbal lock.
struct Quat
{
    f32 x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;

    constexpr Quat() = default;
    constexpr Quat(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}

    [[nodiscard]] static Quat Identity() { return {}; }

    /// Rotação em torno de eixo normalizado.
    [[nodiscard]] static Quat FromAxisAngle(Vec3 axis, f32 radians)
    {
        axis = axis.Normalized();
        const f32 h = radians * 0.5f;
        const f32 s = std::sin(h);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(h)};
    }

    /// Euler (graus, ordem YXZ — yaw, pitch, roll) para quaternion.
    [[nodiscard]] static Quat FromEulerDegrees(Vec3 eulerDeg)
    {
        const f32 cy = std::cos(Radians(eulerDeg.y) * 0.5f), sy = std::sin(Radians(eulerDeg.y) * 0.5f);
        const f32 cp = std::cos(Radians(eulerDeg.x) * 0.5f), sp = std::sin(Radians(eulerDeg.x) * 0.5f);
        const f32 cr = std::cos(Radians(eulerDeg.z) * 0.5f), sr = std::sin(Radians(eulerDeg.z) * 0.5f);
        return {
            sp * cy * cr + cp * sy * sr,
            cp * sy * cr - sp * cy * sr,
            cp * cy * sr - sp * sy * cr,
            cp * cy * cr + sp * sy * sr
        };
    }

    [[nodiscard]] constexpr Quat operator*(const Quat& o) const
    {
        return {
            w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w,
            w * o.w - x * o.x - y * o.y - z * o.z
        };
    }

    /// Roda um vetor por este quaternion.
    [[nodiscard]] Vec3 Rotate(const Vec3& v) const
    {
        const Vec3 q{x, y, z};
        const Vec3 t = Vec3::Cross(q, v) * 2.0f;
        return v + t * w + Vec3::Cross(q, t);
    }

    /// Conjugado (inverso de quaternion unitário).
    [[nodiscard]] constexpr Quat Conjugated() const { return {-x, -y, -z, w}; }

    /// Euler em graus (ordem YXZ — inversa de FromEulerDegrees).
    [[nodiscard]] Vec3 ToEulerDegrees() const
    {
        // YXZ extrinsic (Tait-Bryan): yaw=Y, pitch=X, roll=Z
        const f32 sinp = 2.0f * (w * x - y * z);
        Vec3 e;
        e.x = Degrees(std::asin(std::clamp(sinp, -1.0f, 1.0f)));            // pitch
        e.y = Degrees(std::atan2(2.0f * (w * y + x * z),                    // yaw
                                 1.0f - 2.0f * (x * x + y * y)));
        e.z = Degrees(std::atan2(2.0f * (w * z + x * y),                    // roll
                                 1.0f - 2.0f * (y * y + z * z)));
        return e;
    }

    [[nodiscard]] f32 Length() const { return std::sqrt(x*x + y*y + z*z + w*w); }

    [[nodiscard]] Quat Normalized() const
    {
        const f32 len = Length();
        return (len > kEpsilon) ? Quat{x/len, y/len, z/len, w/len} : Quat{};
    }

    [[nodiscard]] constexpr bool operator==(const Quat& o) const
    {
        return x == o.x && y == o.y && z == o.z && w == o.w;
    }
};

// ------------------------------------------------------------------- Mat4

/// Matriz 4x4 column-major (compatível com Vulkan / GLSL).
struct Mat4
{
    // m[col][row]
    f32 m[4][4] = {
        {1, 0, 0, 0},
        {0, 1, 0, 0},
        {0, 0, 1, 0},
        {0, 0, 0, 1}
    };

    [[nodiscard]] static constexpr Mat4 Identity() { return {}; }

    /// Transposta.
    [[nodiscard]] constexpr Mat4 Transposed() const
    {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int rI = 0; rI < 4; ++rI)
                r.m[c][rI] = m[rI][c];
        return r;
    }

    /// Multiplicação de matrizes (this * o).
    [[nodiscard]] constexpr Mat4 operator*(const Mat4& o) const
    {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
        {
            f32 res[4];
            for (int rI = 0; rI < 4; ++rI)
            {
                res[rI] = m[0][rI] * o.m[c][0] + m[1][rI] * o.m[c][1]
                        + m[2][rI] * o.m[c][2] + m[3][rI] * o.m[c][3];
            }
            for (int rI = 0; rI < 4; ++rI) r.m[c][rI] = res[rI];
        }
        return r;
    }

    /// Transforma um ponto (w=1).
    [[nodiscard]] constexpr Vec4 operator*(const Vec4& v) const
    {
        return {
            m[0][0]*v.x + m[1][0]*v.y + m[2][0]*v.z + m[3][0]*v.w,
            m[0][1]*v.x + m[1][1]*v.y + m[2][1]*v.z + m[3][1]*v.w,
            m[0][2]*v.x + m[1][2]*v.y + m[2][2]*v.z + m[3][2]*v.w,
            m[0][3]*v.x + m[1][3]*v.y + m[2][3]*v.z + m[3][3]*v.w
        };
    }

    /// Compose TRS (translate * rotate * scale).
    [[nodiscard]] static Mat4 Compose(const Vec3& translation, const Quat& rotation, const Vec3& scale)
    {
        Mat4 r;
        // colunas base: escala aplicada à rotação
        const Vec3 sx = rotation.Rotate(Vec3::Right())   * scale.x;
        const Vec3 sy = rotation.Rotate(Vec3::Up())      * scale.y;
        const Vec3 sz = rotation.Rotate(Vec3::Forward()) * scale.z;
        r.m[0][0]=sx.x; r.m[0][1]=sx.y; r.m[0][2]=sx.z; r.m[0][3]=0;
        r.m[1][0]=sy.x; r.m[1][1]=sy.y; r.m[1][2]=sy.z; r.m[1][3]=0;
        r.m[2][0]=sz.x; r.m[2][1]=sz.y; r.m[2][2]=sz.z; r.m[2][3]=0;
        r.m[3][0]=translation.x; r.m[3][1]=translation.y; r.m[3][2]=translation.z; r.m[3][3]=1;
        return r;
    }

    /// Inversa genérica 4x4 (cofatores). Det=0 devolve identidade.
    [[nodiscard]] static Mat4 Inverse(const Mat4& mat)
    {
        const f32 (&a)[4][4] = mat.m;
        // cofatores 2x2
        const f32 s0 = a[0][0]*a[1][1] - a[1][0]*a[0][1];
        const f32 s1 = a[0][0]*a[1][2] - a[1][0]*a[0][2];
        const f32 s2 = a[0][0]*a[1][3] - a[1][0]*a[0][3];
        const f32 s3 = a[0][1]*a[1][2] - a[1][1]*a[0][2];
        const f32 s4 = a[0][1]*a[1][3] - a[1][1]*a[0][3];
        const f32 s5 = a[0][2]*a[1][3] - a[1][2]*a[0][3];

        const f32 c5 = a[2][2]*a[3][3] - a[3][2]*a[2][3];
        const f32 c4 = a[2][1]*a[3][3] - a[3][1]*a[2][3];
        const f32 c3 = a[2][1]*a[3][2] - a[3][1]*a[2][2];
        const f32 c2 = a[2][0]*a[3][3] - a[3][0]*a[2][3];
        const f32 c1 = a[2][0]*a[3][2] - a[3][0]*a[2][2];
        const f32 c0 = a[2][0]*a[3][1] - a[3][0]*a[2][1];

        const f32 det = s0*c5 - s1*c4 + s2*c3 + s3*c2 - s4*c1 + s5*c0;
        if (det == 0.0f) return Mat4::Identity();
        const f32 invDet = 1.0f / det;

        Mat4 r;
        r.m[0][0] = ( a[1][1]*c5 - a[1][2]*c4 + a[1][3]*c3) * invDet;
        r.m[0][1] = (-a[0][1]*c5 + a[0][2]*c4 - a[0][3]*c3) * invDet;
        r.m[0][2] = ( a[3][1]*s5 - a[3][2]*s4 + a[3][3]*s3) * invDet;
        r.m[0][3] = (-a[2][1]*s5 + a[2][2]*s4 - a[2][3]*s3) * invDet;

        r.m[1][0] = (-a[1][0]*c5 + a[1][2]*c2 - a[1][3]*c1) * invDet;
        r.m[1][1] = ( a[0][0]*c5 - a[0][2]*c2 + a[0][3]*c1) * invDet;
        r.m[1][2] = (-a[3][0]*s5 + a[3][2]*s2 - a[3][3]*s1) * invDet;
        r.m[1][3] = ( a[2][0]*s5 - a[2][2]*s2 + a[2][3]*s1) * invDet;

        r.m[2][0] = ( a[1][0]*c4 - a[1][1]*c2 + a[1][3]*c0) * invDet;
        r.m[2][1] = (-a[0][0]*c4 + a[0][1]*c2 - a[0][3]*c0) * invDet;
        r.m[2][2] = ( a[3][0]*s4 - a[3][1]*s2 + a[3][3]*s0) * invDet;
        r.m[2][3] = (-a[2][0]*s4 + a[2][1]*s2 - a[2][3]*s0) * invDet;

        r.m[3][0] = (-a[1][0]*c3 + a[1][1]*c1 - a[1][2]*c0) * invDet;
        r.m[3][1] = ( a[0][0]*c3 - a[0][1]*c1 + a[0][2]*c0) * invDet;
        r.m[3][2] = (-a[3][0]*s3 + a[3][1]*s1 - a[3][2]*s0) * invDet;
        r.m[3][3] = ( a[2][0]*s3 - a[2][1]*s1 + a[2][2]*s0) * invDet;
        return r;
    }

    /// Vista orbital simplificada (olha para target a partir de eye).
    [[nodiscard]] static Mat4 LookAt(Vec3 eye, Vec3 target, Vec3 up)
    {
        const Vec3 f = (target - eye).Normalized();   // frente
        const Vec3 r = Vec3::Cross(f, up).Normalized();
        const Vec3 u = Vec3::Cross(r, f);
        Mat4 view;
        view.m[0][0]=r.x;  view.m[0][1]=u.x;  view.m[0][2]=-f.x; view.m[0][3]=0;
        view.m[1][0]=r.y;  view.m[1][1]=u.y;  view.m[1][2]=-f.y; view.m[1][3]=0;
        view.m[2][0]=r.z;  view.m[2][1]=u.z;  view.m[2][2]=-f.z; view.m[2][3]=0;
        view.m[3][0]=-Vec3::Dot(r, eye);
        view.m[3][1]=-Vec3::Dot(u, eye);
        view.m[3][2]= Vec3::Dot(f, eye);
        view.m[3][3]=1;
        return view;
    }

    /// Perspetiva (Vulkan: profundidade 0..1, Y invertida para clip-space).
    /// Vulkan clip-space tem +Y para baixo; sem este flip a imagem fica de
    /// cabeça para baixo relativamente à convenção OpenGL.
    [[nodiscard]] static Mat4 Perspective(f32 fovYRadians, f32 aspect, f32 zNear, f32 zFar)
    {
        const f32 tanHalf = std::tan(fovYRadians * 0.5f);
        Mat4 r;
        r.m[0][0] = 1.0f / (aspect * tanHalf);
        r.m[1][1] = -1.0f / tanHalf; // flip Y (Vulkan)
        r.m[2][2] = zFar / (zNear - zFar);
        r.m[2][3] = -1.0f;
        r.m[3][2] = -(zFar * zNear) / (zFar - zNear);
        return r;
    }

    /// Perspetiva OpenGL (Y sem flip) — usada em testes e futuras ferramentas.
    [[nodiscard]] static Mat4 PerspectiveGL(f32 fovYRadians, f32 aspect, f32 zNear, f32 zFar)
    {
        const f32 tanHalf = std::tan(fovYRadians * 0.5f);
        Mat4 r;
        r.m[0][0] = 1.0f / (aspect * tanHalf);
        r.m[1][1] = 1.0f / tanHalf;
        r.m[2][2] = zFar / (zNear - zFar);
        r.m[2][3] = -1.0f;
        r.m[3][2] = -(zFar * zNear) / (zFar - zNear);
        return r;
    }
};

} // namespace vygo::vc::math
