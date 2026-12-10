package web

import (
	"embed"
	"io/fs"
)

//go:embed all:static
var staticFS embed.FS

// Static 返回嵌入的前端静态文件系统（internal/web/static）。
// 该目录由 scripts/build-web.sh 从 webscreen/dist 拷贝生成；仓库保留占位 index.html。
// 前端托管默认关闭，运行时用 --serve-web 开启（单文件部署）。
func Static() (fs.FS, error) {
	return fs.Sub(staticFS, "static")
}
