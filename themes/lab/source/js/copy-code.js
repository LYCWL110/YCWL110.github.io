/**
 * Code block copy button for Hexo lab theme
 * Adds a "复制" button to each code block in article content
 */
document.addEventListener('DOMContentLoaded', () => {
    const codeBlocks = document.querySelectorAll('.prose-custom pre');

    codeBlocks.forEach((pre) => {
        // Skip if already has a copy button
        if (pre.querySelector('.copy-btn')) return;
        if (pre.querySelector('.copy-tooltip')) return;

        const wrapper = document.createElement('div');
        wrapper.className = 'relative group/code';

        const btn = document.createElement('button');
        btn.className = 'copy-btn absolute top-[12px] right-[12px] z-10 px-[12px] py-[6px] rounded-[8px] bg-white/[0.08] border border-white/[0.1] text-[12px] text-white/50 hover:text-white hover:bg-white/[0.15] transition-all duration-300 opacity-0 group-hover/code:opacity-100 tracking-wide backdrop-blur-sm';
        btn.textContent = '复制';
        btn.setAttribute('aria-label', '复制代码');

        btn.addEventListener('click', async () => {
            const code = pre.querySelector('code');
            const text = code ? code.textContent : pre.textContent;

            try {
                await navigator.clipboard.writeText(text);
                btn.textContent = '已复制';
                btn.classList.add('!text-green-400', '!border-green-400/30');
                setTimeout(() => {
                    btn.textContent = '复制';
                    btn.classList.remove('!text-green-400', '!border-green-400/30');
                }, 2000);
            } catch {
                btn.textContent = '复制失败';
                setTimeout(() => { btn.textContent = '复制'; }, 2000);
            }
        });

        pre.parentNode.insertBefore(wrapper, pre);
        wrapper.appendChild(pre);
        wrapper.appendChild(btn);
    });
});
