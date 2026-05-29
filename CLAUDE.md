
# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## 项目概述

基于 Hexo 8.x 的静态博客，部署到 GitHub Pages。博客名"学习分享实验室"，内容主题为 C++ 编程、数据结构和算法。

## 常用命令

使用 **yarn** 作为包管理器：

```bash
# 安装依赖
yarn install

# 本地开发服务器（默认 http://localhost:4000）
yarn server
# 或 npx hexo server

# 生成静态文件
yarn build
# 或 npx hexo generate

# 清理生成文件
yarn clean
# 或 npx hexo clean

# 部署到 GitHub Pages
yarn deploy
# 或 npx hexo deploy

# 创建新文章
npx hexo new "文章标题"
```

## 架构

```
_config.yml          # Hexo 主配置：站点信息、URL、部署、SEO 插件配置
themes/lab/          # 自定义主题"lab"（暗色 + 视频背景 + 玻璃态卡片）
  layout/
    layout.ejs        # 主布局（动态 SEO 标题、视频背景、Tailwind CDN）
    index.ejs         # 首页（Hero + 内容展示 + 最新文章卡片）
    post.ejs          # 文章详情页（文章内容、标签、前后导航）
    archive.ejs       # 归档页（按年份分组展示文章）
    category.ejs      # 分类页（分类卡片网格）
    tag.ejs           # 标签页（标签云）
    page.ejs          # 通用页面模板
    _partial/
      header.ejs      # 导航栏（Logo 链接首页 + 导航菜单 + GitHub 图标）
      footer.ejs      # 友情链接区
source/
  _posts/             # Markdown 格式文章（Front-matter: title, date, tags, categories）
scaffolds/           # hexo new 命令的模板
  post.md             # 文章模板
```

## 插件

| 插件 | 用途 |
|---|---|
| `hexo-generator-sitemap` | 生成 sitemap.xml / sitemap.txt |
| `hexo-generator-feed` | 生成 Atom RSS (atom.xml) |

## 关键信息

- **包管理器**: `yarn`
- **主题**: 自定义 `lab` 主题，Tailwind CSS CDN（含 `text-gradient`、`btn-glow-dark/light` 自定义样式），字体：楷体
- **部署目标**: git 推送到 `https://github.com/LYCWL110/YCWL110.github.io.git` → `main` 分支
- **站点 URL**: `https://lycwl110.github.io/YCWL110.github.io/`（root: `/YCWL110.github.io/`）
- **语言**: `zh-CN`，语法高亮: `highlight.js`
- **文章 URL 格式**: `:year/:month/:day/:title/`，Front-matter 格式
- **本地开发**: `yarn server` → http://localhost:4000
- **跳过渲染**: `source/` 下的 CNAME、README.md 等需要在 `_config.yml` 的 `skip_render` 中排除
