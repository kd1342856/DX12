#pragma once

// 隠れ場所(押入れ)。家のモデルの "...Oshiire_Carcass"(押入れの箱)のノードから中の空間を求め、
// 同じ押入れの襖("...Oshiire_..Fusuma.._Open"。天袋は除く)が全部閉まっている間、中にいるPlayerを「隠れている」とみなす。
// GhostAIがハント中に使う(視認中に隠れられたら襖を開けて見つける / 見られずに隠れたらその辺りを巡回するだけ)。
namespace HidingSpot
{
    struct Spot
    {
        Entity entity = INVALID_ENTITY;   // 家のモデル
        const void* modelData = nullptr;  // キャッシュが古くなっていないかの確認用
        std::vector<int> fusumaAnims;     // この押入れの襖のアニメーション番号
        std::vector<Math::Vector3> fusumaCenters; // 各襖(fusumaAnimsと同じ順)の閉まっている時の中心
        Math::Vector3 boundsMin;          // 中の空間(ワールドAABB)
        Math::Vector3 boundsMax;
        Math::Vector3 frontPos;           // 襖の前(ゴーストが立って襖を開ける位置。正面の中央)
        Math::Vector3 outDir;             // 押入れの中から襖の外へ向かう水平方向
        float frontHalfWidth = 0.0f;      // 正面に沿った立ち位置の範囲(frontPosからの距離)
    };

    // glTFファイルを直接読んで、名前がsuffixで終わるノードのメッシュAABB(モデル空間)を集める。
    // 家のモデルはStaticで読み込まれ、AssimpのaiProcess_OptimizeGraphでアニメーションしないノード
    // (押入れの箱"..Oshiire_Carcass"や枠"..Frame")が統合されて名前ごと消えるため、ModelDataのノードからは探せない。
    // 座標はAssimpのaiProcess_ConvertToLeftHandedに合わせてZを反転した左手系にする。
    struct NamedAABB
    {
        std::string name;
        Math::Vector3 min, max;
    };
    std::vector<NamedAABB> LoadNodeAABBsFromGltf(const std::string& path, const std::vector<std::string>& suffixes);

    // モデル空間のAABBをエンティティのワールド行列で変換する
    void TransformAABB(const Math::Vector3& mn, const Math::Vector3& mx, const Math::Matrix& world, Math::Vector3& outMin, Math::Vector3& outMax);

    std::vector<Spot>& Spots();

    void Rebuild();

    // 押入れの正面(襖の外)で、posに一番近い立ち位置。ゴーストが襖を開けて覗き込む位置
    Math::Vector3 GetFrontPosNear(const Spot& spot, const Math::Vector3& pos);

    // キャッシュが今のシーンのものか(シーンが変わったら作り直す)
    bool IsCacheValid();

    const std::vector<Spot>& GetSpots();

    bool IsFusumaClosed(const Spot& spot);

    bool IsInside(const Spot& spot, const Math::Vector3& pos);

    // posが押入れの中で、その押入れの襖が全部閉まっていれば、その押入れの番号を返す(隠れていなければ-1)
    int FindHiding(const Math::Vector3& pos);

    // 押入れの襖を開ける(ゴーストが隠れたPlayerを見つけた時)。
    // nearPosを渡すと、閉まっている時にnearPosに一番近い襖を1枚だけ開ける。引き違いの襖は左を開けると右の位置へ、
    // 右を開けると左の位置へ滑るので、左右を同時に開けると入れ替わるだけで入口がまた塞がってしまう。
    void OpenFusuma(const Spot& spot, float soundVolume, const Math::Vector3* nearPos = nullptr);
}
