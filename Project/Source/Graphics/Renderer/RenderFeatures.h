#pragma once
// 描画の追加機能をまとめたもの(Pch.h には入れていない。1フレームの描画を組み立てる .cpp が読み込む)
// Pch.h に入れると、ここのヘッダーを変えるたびに全ての .cpp がコンパイルし直しになるため分けている。

// 露出・ブラー・霧
#include "AutoExposure.h"
#include "MotionBlur.h"
#include "VolumetricFog.h"

// パストレーサー(見た目の比較用)
#include "PathTracer.h"
#include "ReferenceCompare.h"

// デバッグ表示
#include "PixelProbe.h"
#include "BufferViewer.h"
#include "ShadowViewer.h"
#include "ProbeViewer.h"
#include "MaterialPreview.h"
