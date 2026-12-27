import { brand } from "@ascii-chat/shared/brand";
import { Heading } from "@ascii-chat/shared/components";

export default function HeroHeader() {
  return (
    <header className="mb-12 sm:mb-16 text-center">
      <Heading
        level={1}
        className="text-4xl sm:text-5xl md:text-6xl font-bold mb-4"
        id="ascii-chat"
        anchorLink={false}
      >
        <span className="text-cyan-400">{brand.mark.left[0]}</span>
        <span className="text-purple-400">{brand.mark.left[1]}</span> <span className="text-cyan-400">ascii</span>
        <span className="text-gray-500">-</span>
        <span className="text-teal-400">chat</span> <span className="text-pink-400">{brand.mark.right[0]}</span>
        <span className="text-purple-400">{brand.mark.right[1]}</span>
      </Heading>
      <p className="text-lg sm:text-xl md:text-2xl text-gray-300 mb-2">
        {brand.motto.title}
      </p>
      <p className="text-sm sm:text-base text-gray-400">
        {brand.siteDescription.slice(0, -1)}
      </p>
    </header>
  );
}
