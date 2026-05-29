# Web Development Optimization Skill

Optimize static websites, EJS/Tailwind CSS templates, Hexo blogs with focus on performance, accessibility, and UX.

## Core Principles

- **Progressive Enhancement**: Core content works without JS, enhanced with JS when available
- **Mobile-First**: Design and test for mobile viewports first, then scale up
- **Semantic HTML**: Use proper HTML5 semantic elements (article, nav, section, aside) instead of div soup
- **Performance**: Minimize CSS/JS, optimize images, leverage CDN, avoid render-blocking resources
- **Accessibility**: ARIA labels, color contrast, keyboard navigation, focus management

## Tailwind CSS Best Practices

- Use utility classes directly in HTML; avoid @apply in CSS unless absolutely necessary
- Group related utilities logically (layout → spacing → typography → visual → state)
- Use responsive prefixes consistently: `md:` (768px+), `lg:` (1024px+)
- Prefer `gap` over margin for spacing in flex/grid layouts
- Use Tailwind's built-in `prose` plugin for article content styling if available

## Hexo EJS Template Guidelines

- Use `<%- partial('_partial/name') %>` for reusable components
- Use `<%= variable %>` for escaped output, `<%- variable %>` for HTML output
- Hexo built-in helpers: `date()`, `tagcloud()`, `list_categories()`, `list_tags()`, `list_archives()`
- Page variables: `page.title`, `page.date`, `page.tags`, `page.categories`, `page.content`
- Site variables: `config.title`, `site.posts`, `site.categories`, `site.tags`
- Post listing: `site.posts.sort('date', -1)` for chronological order

## Static Site SEO Checklist

- Each page must have unique `<title>` and `<meta description>`
- Use Open Graph meta tags for social sharing (og:title, og:description, og:image)
- Include canonical URL
- Ensure semantic heading hierarchy (h1 → h2 → h3, no skipping)
- Add structured data (JSON-LD) for articles if applicable
- Generate sitemap.xml and robots.txt

## Code Review Focus Areas

1. Does the HTML use semantic elements?
2. Are colors and spacing consistent with the design system?
3. Is the template responsive at all breakpoints?
4. Are Hexo template variables used correctly?
5. Is there redundant CSS or can it be simplified with Tailwind utilities?
6. Are external links using `target="_blank" rel="noopener noreferrer"`?
